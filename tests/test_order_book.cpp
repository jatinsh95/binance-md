// Minimal test framework — no external deps, works on both Linux and macOS
#include "order_book.hpp"
#include <cassert>
#include <iostream>
#include <vector>

using namespace blc;

static int passed = 0;
static int failed = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "FAIL: " #expr " at " __FILE__ ":" << __LINE__ << "\n"; \
            ++failed; \
        } else { \
            ++passed; \
        } \
    } while(0)

// ---- Helpers -----------------------------------------------------------

static Timestamp fake_ts() { return {1700000000LL, 0}; }

// Build a depth5 payload with up to 5 bid/ask levels
static std::string make_depth5(
    std::vector<std::pair<std::string,std::string>> bids,
    std::vector<std::pair<std::string,std::string>> asks)
{
    std::string s = R"({"lastUpdateId":1000,"bids":[)";
    for (size_t i = 0; i < bids.size(); ++i) {
        if (i) s += ',';
        s += "[\"" + bids[i].first + "\",\"" + bids[i].second + "\"]";
    }
    s += R"(],"asks":[)";
    for (size_t i = 0; i < asks.size(); ++i) {
        if (i) s += ',';
        s += "[\"" + asks[i].first + "\",\"" + asks[i].second + "\"]";
    }
    s += "]}";
    return s;
}

// Build a depthUpdate payload
static std::string make_depth_diff(
    uint64_t U, uint64_t u,
    std::vector<std::pair<std::string,std::string>> bids,
    std::vector<std::pair<std::string,std::string>> asks)
{
    std::string s = R"({"e":"depthUpdate","E":1700000000000,"s":"BTCUSDT",)";
    s += "\"U\":" + std::to_string(U) + ",\"u\":" + std::to_string(u) + ",";
    s += "\"b\":[";
    for (size_t i = 0; i < bids.size(); ++i) {
        if (i) s += ',';
        s += "[\"" + bids[i].first + "\",\"" + bids[i].second + "\"]";
    }
    s += "],\"a\":[";
    for (size_t i = 0; i < asks.size(); ++i) {
        if (i) s += ',';
        s += "[\"" + asks[i].first + "\",\"" + asks[i].second + "\"]";
    }
    s += "]}";
    return s;
}

// ---- Tests -------------------------------------------------------------

void test_depth5_seeds_book() {
    OrderBook book("BTCUSDT");
    TopOfBook captured{};
    char last_type = 0;

    book.set_snapshot_cb([&](const Timestamp&, uint64_t, char t, char, const TopOfBook& tob){
        last_type = t;
        captured  = tob;
    });

    CHECK(!book.is_ready());

    auto d5 = make_depth5(
        {{"29000.00","1.5"}, {"28999.00","2.0"}},
        {{"29001.00","0.5"}, {"29002.00","1.0"}}
    );
    book.apply_depth5(d5, fake_ts());

    CHECK(book.is_ready());
    CHECK(last_type == 'S');
    // Best bid = 29000.00 → 2900000000000
    CHECK(captured.bids[0] == scale_price(29000.00));
    CHECK(captured.bids[1] == scale_price(28999.00));
    // Best ask = 29001.00
    CHECK(captured.asks[0] == scale_price(29001.00));
}

void test_diff_adds_and_removes_level() {
    OrderBook book("BTCUSDT");
    TopOfBook captured{};

    book.set_snapshot_cb([&](const Timestamp&, uint64_t, char, char, const TopOfBook& tob){
        captured = tob;
    });

    // Seed
    auto d5 = make_depth5(
        {{"29000.00","1.0"}},
        {{"29001.00","1.0"}}
    );
    book.apply_depth5(d5, fake_ts());

    // Add a new bid level
    auto diff1 = make_depth_diff(1001, 1001,
        {{"28998.00","3.0"}}, {});
    bool ok = book.apply_depth_diff(diff1, fake_ts());
    CHECK(ok);
    // Two bid levels now; best = 29000
    CHECK(captured.bids[0] == scale_price(29000.00));
    CHECK(captured.bids[1] == scale_price(28998.00));

    // Remove best bid (qty=0)
    auto diff2 = make_depth_diff(1002, 1002,
        {{"29000.00","0.0"}}, {});
    ok = book.apply_depth_diff(diff2, fake_ts());
    CHECK(ok);
    // Best bid now 28998
    CHECK(captured.bids[0] == scale_price(28998.00));
    CHECK(captured.bids[1] == 0); // empty slot
}

void test_seq_gap_resets_book() {
    OrderBook book("BTCUSDT");
    int snap_count = 0;
    book.set_snapshot_cb([&](const Timestamp&, uint64_t, char, char, const TopOfBook&){
        ++snap_count;
    });

    auto d5 = make_depth5({{"29000.00","1.0"}}, {{"29001.00","1.0"}});
    book.apply_depth5(d5, fake_ts());
    CHECK(book.is_ready());
    snap_count = 0;

    // Apply contiguous diff
    auto diff1 = make_depth_diff(1001, 1001, {}, {});
    book.apply_depth_diff(diff1, fake_ts());
    CHECK(book.is_ready());

    // Introduce a gap: U=1005 but last_u=1001 → gap
    auto diff_gap = make_depth_diff(1005, 1006, {}, {});
    bool ok = book.apply_depth_diff(diff_gap, fake_ts());
    CHECK(!ok);
    CHECK(!book.is_ready()); // book should be reset
}

void test_top5_capped_at_5() {
    OrderBook book("BTCUSDT");
    TopOfBook captured{};
    book.set_snapshot_cb([&](const Timestamp&, uint64_t, char, char, const TopOfBook& tob){
        captured = tob;
    });

    // Seed with 5 bid levels
    auto d5 = make_depth5(
        {{"29000","1"},{"28999","1"},{"28998","1"},{"28997","1"},{"28996","1"}},
        {{"29001","1"},{"29002","1"},{"29003","1"},{"29004","1"},{"29005","1"}}
    );
    book.apply_depth5(d5, fake_ts());

    // Add a 6th level via diff
    auto diff = make_depth_diff(1001, 1001, {{"28995","2.0"}}, {});
    book.apply_depth_diff(diff, fake_ts());

    // After adding 28995 (rank-6), top5 bids should be 29000..28996.
    // 28995 must NOT appear at bids[4] — top5() only iterates 5 entries.
    CHECK(captured.bids[0] == scale_price(29000.0));
    CHECK(captured.bids[1] == scale_price(28999.0));
    CHECK(captured.bids[2] == scale_price(28998.0));
    CHECK(captured.bids[3] == scale_price(28997.0));
    CHECK(captured.bids[4] == scale_price(28996.0));
}

// ---- Main --------------------------------------------------------------

int main() {
    test_depth5_seeds_book();
    test_diff_adds_and_removes_level();
    test_seq_gap_resets_book();
    test_top5_capped_at_5();

    std::cout << "Results: " << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
