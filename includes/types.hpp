#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace blc {

// ---- Timestamp --------------------------------------------------------
struct Timestamp {
    int64_t  tsec  = 0;
    int32_t  tnsec = 0;
};

// ---- Stream kind -------------------------------------------------------
enum class StreamKind : uint8_t {
    DepthDiff = 0,
    Depth5    = 1,
    Trade     = 2,
};

inline std::string_view stream_kind_str(StreamKind k) {
    switch (k) {
        case StreamKind::DepthDiff: return "depth_diff";
        case StreamKind::Depth5:    return "depth5";
        case StreamKind::Trade:     return "trade";
    }
    return "unknown";
}

// ---- A parsed inbound message (one row in market_data CSV) -------------
struct MarketMessage {
    Timestamp   recv_ts;
    std::string venue;          // "spot" or "usdm"
    StreamKind  stream_kind;
    uint32_t    shard_id   = 0;
    uint32_t    conn_epoch = 0;
    uint64_t    conn_seq   = 0;
    std::string symbol;         // uppercase
    std::string payload_json;   // minified inner Binance object
};

// ---- Price / qty scaling -----------------------------------------------
// Binance sends strings like "29000.50" for price, "0.00142" for qty.
// We scale by PRICE_SCALE / QTY_SCALE (10^8 = satoshi-style).
//
// price_ticks = round( price_double * PRICE_SCALE )
// qty_ticks   = round( qty_double   * QTY_SCALE  )
//
// This is deterministic and lossless for up to 8 decimal places.
static constexpr int64_t PRICE_SCALE = 100'000'000LL; // 1e8
static constexpr int64_t QTY_SCALE   = 100'000'000LL; // 1e8

inline int64_t scale_price(double v) {
    return static_cast<int64_t>(v * static_cast<double>(PRICE_SCALE) + 0.5);
}
inline int64_t scale_qty(double v) {
    return static_cast<int64_t>(v * static_cast<double>(QTY_SCALE) + 0.5);
}

// ---- Top-of-book snapshot (5 levels) -----------------------------------
struct TopOfBook {
    static constexpr int LEVELS = 5;
    int64_t bids[LEVELS]      = {};
    int64_t bid_sizes[LEVELS] = {};
    int64_t asks[LEVELS]      = {};
    int64_t ask_sizes[LEVELS] = {};
};

} // namespace blc
