#include "order_book.hpp"
#include "metrics.hpp"
#include <cstring>
#include <stdexcept>
#include <charconv>
#include <cmath>

// We use a minimal hand-rolled JSON field extractor to avoid heavy allocation
// on the hot path. For a production system you'd use simdjson's on-demand API.
// Here we parse the specific Binance depth/trade shapes we know statically.

namespace blc {

// ---- Minimal JSON helpers (no heap allocation for simple cases) ---------

// Find value of a string-valued key in a flat JSON object.
// Returns empty string_view if not found.
static std::string_view json_str_field(std::string_view json, std::string_view key) {
    // Look for "key":"VALUE" or "key": "VALUE"
    std::string needle;
    needle.reserve(key.size() + 3);
    needle += '"'; needle += key; needle += '"';

    auto pos = json.find(needle);
    if (pos == std::string_view::npos) return {};
    pos += needle.size();
    while (pos < json.size() && (json[pos] == ':' || json[pos] == ' ')) ++pos;
    if (pos >= json.size() || json[pos] != '"') return {};
    ++pos;
    auto end = json.find('"', pos);
    if (end == std::string_view::npos) return {};
    return json.substr(pos, end - pos);
}

// Extract a numeric field value (up to first non-digit/dot/minus after ':')
static std::string_view json_num_field(std::string_view json, std::string_view key) {
    std::string needle;
    needle.reserve(key.size() + 3);
    needle += '"'; needle += key; needle += '"';
    auto pos = json.find(needle);
    if (pos == std::string_view::npos) return {};
    pos += needle.size();
    while (pos < json.size() && (json[pos] == ':' || json[pos] == ' ')) ++pos;
    if (pos >= json.size()) return {};
    auto start = pos;
    while (pos < json.size()) {
        char c = json[pos];
        if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\n') break;
        ++pos;
    }
    return json.substr(start, pos - start);
}

// Parse a price/qty string like "29000.50" → scaled int64
static int64_t parse_price(std::string_view s) {
    // Manual fast path: avoid locale-sensitive strtod
    bool neg = false;
    size_t i = 0;
    if (!s.empty() && s[0] == '-') { neg = true; ++i; }
    int64_t ipart = 0;
    for (; i < s.size() && s[i] != '.'; ++i) ipart = ipart * 10 + (s[i] - '0');
    int64_t fpart = 0;
    int     fdigs = 0;
    if (i < s.size() && s[i] == '.') {
        ++i;
        for (; i < s.size() && fdigs < 8; ++i, ++fdigs) fpart = fpart * 10 + (s[i] - '0');
    }
    // Pad fpart to 8 decimals
    static constexpr int64_t pow10[9] = {1,10,100,1000,10000,100000,1000000,10000000,100000000};
    int64_t ticks = ipart * PRICE_SCALE + fpart * pow10[8 - fdigs];
    return neg ? -ticks : ticks;
}

// Parse a JSON array of [price, qty] pairs: [["29000.00","0.5"],["28999.00","1.0"],...]
// Calls fn(price_ticks, qty_ticks) for each entry.
template<typename Fn>
static void parse_level_array(std::string_view json, Fn fn) {
    // Find '[' opening
    auto pos = json.find('[');
    if (pos == std::string_view::npos) return;
    ++pos;

    while (pos < json.size()) {
        // Skip to next '['
        auto sub = json.find('[', pos);
        if (sub == std::string_view::npos) break;
        ++sub;
        // Price string
        auto q1 = json.find('"', sub);  if (q1 == std::string_view::npos) break; ++q1;
        auto q2 = json.find('"', q1);   if (q2 == std::string_view::npos) break;
        auto price_sv = json.substr(q1, q2 - q1);
        // Qty string
        auto q3 = json.find('"', q2+1); if (q3 == std::string_view::npos) break; ++q3;
        auto q4 = json.find('"', q3);   if (q4 == std::string_view::npos) break;
        auto qty_sv = json.substr(q3, q4 - q3);

        fn(parse_price(price_sv), parse_price(qty_sv));

        pos = q4 + 1;
    }
}

// -------------------------------------------------------------------------

OrderBook::OrderBook(std::string symbol)
    : symbol_(std::move(symbol)) {}

// Find the matching closing bracket for an outer '[' at position start.
// Returns the index of the matching ']', or npos if not found.
static size_t find_matching_bracket(const std::string& s, size_t start) {
    int depth = 0;
    for (size_t i = start; i < s.size(); ++i) {
        if (s[i] == '[') ++depth;
        else if (s[i] == ']') { if (--depth == 0) return i; }
    }
    return std::string::npos;
}

void OrderBook::apply_depth5(const std::string& json, const Timestamp& ts) {
    // depth5 payload shape: {"lastUpdateId":..., "bids":[...], "asks":[...]}
    // This is a REPLACE snapshot for the top 5 levels only.
    // We reseed bids/asks entirely from this snapshot then set seeded=true.

    bids_.clear();
    asks_.clear();

    // Find bids array — use bracket matching so nested arrays work correctly
    auto bpos = json.find("\"bids\"");
    if (bpos != std::string::npos) {
        auto arr_start = json.find('[', bpos);
        if (arr_start != std::string::npos) {
            auto arr_end = find_matching_bracket(json, arr_start);
            if (arr_end != std::string::npos) {
                auto arr = std::string_view(json).substr(arr_start, arr_end - arr_start + 1);
                parse_level_array(arr, [&](int64_t p, int64_t q) {
                    if (q > 0) bids_[p] = q;
                });
            }
        }
    }
    // Find asks array — same bracket matching
    auto apos = json.find("\"asks\"");
    if (apos != std::string::npos) {
        auto arr_start = json.find('[', apos);
        if (arr_start != std::string::npos) {
            auto arr_end = find_matching_bracket(json, arr_start);
            if (arr_end != std::string::npos) {
                auto arr = std::string_view(json).substr(arr_start, arr_end - arr_start + 1);
                parse_level_array(arr, [&](int64_t p, int64_t q) {
                    if (q > 0) asks_[p] = q;
                });
            }
        }
    }

    seeded_ = true;
    emit(ts, 'S', 'N');

    g_metrics.msgs_depth5.fetch_add(1, std::memory_order_relaxed);
}

bool OrderBook::apply_depth_diff(const std::string& json, const Timestamp& ts) {
    // depthUpdate payload shape:
    // {"e":"depthUpdate","E":...,"s":"BTCUSDT","U":..., "u":..., "b":[...],"a":[...]}
    // U = first update ID in event, u = last update ID in event.
    //
    // Sequence logic:
    //   - If not seeded: buffer is implicit here (we only seed from depth5).
    //     Drop events until seeded.
    //   - Once seeded: accept if U <= last_u_+1 (contiguous).
    //     Gap (U > last_u_+1): count, reset seeded so next depth5 reseeds.
    //     Old event (u < last_u_): silently discard.

    auto u_sv = json_num_field(json, "u");
    auto U_sv = json_num_field(json, "U");
    uint64_t u_val = 0, U_val = 0;
    if (!u_sv.empty()) std::from_chars(u_sv.data(), u_sv.data() + u_sv.size(), u_val);
    if (!U_sv.empty()) std::from_chars(U_sv.data(), U_sv.data() + U_sv.size(), U_val);

    if (!seeded_) {
        // Can't apply diff without a seeded book; wait for next depth5.
        return false;
    }

    // Stale event
    if (u_val > 0 && u_val < last_u_) return false;

    // Gap detection
    if (last_u_ > 0 && U_val > last_u_ + 1) {
        g_metrics.seq_gaps.fetch_add(1, std::memory_order_relaxed);
        // Reset and wait for next depth5 to reseed
        seeded_ = false;
        bids_.clear();
        asks_.clear();
        return false;
    }

    if (u_val > 0) last_u_ = u_val;

    // Apply bid diffs
    auto bpos = json.find("\"b\"");
    if (bpos != std::string::npos) {
        auto arr_start = json.find('[', bpos);
        // Better: find matching ']'
        if (arr_start != std::string::npos) {
            // Find matching bracket
            int depth = 0;
            size_t ep = arr_start;
            for (; ep < json.size(); ++ep) {
                if (json[ep] == '[') ++depth;
                else if (json[ep] == ']') { if (--depth == 0) break; }
            }
            auto arr = std::string_view(json).substr(arr_start, ep - arr_start + 1);
            parse_level_array(arr, [&](int64_t p, int64_t q) {
                if (q == 0) bids_.erase(p);
                else        bids_[p] = q;
            });
        }
    }

    // Apply ask diffs
    auto apos = json.find("\"a\"");
    if (apos != std::string::npos) {
        auto arr_start = json.find('[', apos);
        if (arr_start != std::string::npos) {
            int depth = 0;
            size_t ep = arr_start;
            for (; ep < json.size(); ++ep) {
                if (json[ep] == '[') ++depth;
                else if (json[ep] == ']') { if (--depth == 0) break; }
            }
            auto arr = std::string_view(json).substr(arr_start, ep - arr_start + 1);
            parse_level_array(arr, [&](int64_t p, int64_t q) {
                if (q == 0) asks_.erase(p);
                else        asks_[p] = q;
            });
        }
    }

    emit(ts, 'D', 'N');
    g_metrics.msgs_depth_diff.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void OrderBook::note_trade(const std::string& /*json*/, const Timestamp& ts) {
    // Trades do not modify the book; we emit an annotation row with type='T'
    // and side from the trade's m field (market maker = S side, else B).
    // For simplicity emit current top-of-book unchanged.
    if (seeded_) emit(ts, 'T', 'N');
    g_metrics.msgs_trade.fetch_add(1, std::memory_order_relaxed);
}

TopOfBook OrderBook::top5() const {
    TopOfBook tob{};
    int i = 0;
    for (auto it = bids_.begin(); it != bids_.end() && i < TopOfBook::LEVELS; ++it, ++i) {
        tob.bids[i]      = it->first;
        tob.bid_sizes[i] = it->second;
    }
    i = 0;
    for (auto it = asks_.begin(); it != asks_.end() && i < TopOfBook::LEVELS; ++it, ++i) {
        tob.asks[i]      = it->first;
        tob.ask_sizes[i] = it->second;
    }
    return tob;
}

void OrderBook::emit(const Timestamp& ts, char type_char, char side_char) {
    if (!snapshot_cb_) return;
    ++seq_no_;
    snapshot_cb_(ts, seq_no_, type_char, side_char, top5());
}

} // namespace blc
