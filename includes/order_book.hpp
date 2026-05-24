#pragma once
#include "types.hpp"
#include <map>
#include <string>
#include <functional>

namespace blc {

// ---- Diff-based local order book (LOB) ----------------------------------
//
// Algorithm follows Binance's documented diff-stream approach:
//   1. Buffer diff events.
//   2. Once a depth5 snapshot arrives (or REST snapshot in stretch),
//      seed the book and start applying buffered diffs where U <= lastU+1.
//   3. qty == 0 removes the level.
//
// We use std::map<int64_t, int64_t, std::greater<>> for bids (best = begin)
// and std::map<int64_t, int64_t> for asks (best = begin).
// This keeps top-5 extraction O(5) and updates O(log N).
//
// For an HFT hot path you'd replace this with a flat array / skip-list,
// but for the assignment a clean map is correct and explainable.

class OrderBook {
public:
    explicit OrderBook(std::string symbol);

    // Apply a depth5 snapshot (reseeds the top 5 levels).
    // type_char set to 'S'.
    void apply_depth5(const std::string& payload_json, const Timestamp& ts);

    // Apply a depthUpdate differential event.
    // type_char set to 'D'.
    // Returns false if the event must be discarded (sequence gap).
    bool apply_depth_diff(const std::string& payload_json, const Timestamp& ts);

    // Annotate a trade (does NOT change the book; side = 'N').
    // type_char set to 'T'.
    void note_trade(const std::string& payload_json, const Timestamp& ts);

    // True once we have a usable (seeded) book.
    bool is_ready() const { return seeded_; }

    // Snapshot callback type: called after each mutation.
    // Passes: timestamp, seqNo, event type char, side char, TopOfBook.
    using SnapshotCb = std::function<void(
        const Timestamp&, uint64_t, char, char, const TopOfBook&)>;

    void set_snapshot_cb(SnapshotCb cb) { snapshot_cb_ = std::move(cb); }

    const std::string& symbol() const { return symbol_; }

private:
    void apply_levels(const std::string& json_array_bids,
                      const std::string& json_array_asks);
    TopOfBook top5() const;
    void emit(const Timestamp& ts, char type_char, char side_char);

    std::string symbol_;
    bool        seeded_  = false;

    // last sequence numbers from Binance (u field = final update id in event)
    uint64_t last_u_ = 0;

    // bid: descending (best bid = begin)
    std::map<int64_t, int64_t, std::greater<int64_t>> bids_;
    // ask: ascending  (best ask = begin)
    std::map<int64_t, int64_t> asks_;

    uint64_t   seq_no_    = 0;
    SnapshotCb snapshot_cb_;
};

} // namespace blc
