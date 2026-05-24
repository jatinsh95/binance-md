#pragma once
#include "config.hpp"
#include "types.hpp"
#include <functional>

namespace blc {

// Reads a market_data_*.csv and re-delivers each row as a MarketMessage
// in original order — no network required.
// This lets reviewers regenerate *_orderbook.csv from saved data.
void run_replay(const Config& cfg, const std::function<void(const MarketMessage&)>& cb);

} // namespace blc
