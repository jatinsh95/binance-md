#include "metrics.hpp"
#include <sstream>

namespace blc {

Metrics g_metrics;

std::string Metrics::snapshot() const {
    std::ostringstream os;
    os << "msgs=" << msgs_received.load(std::memory_order_relaxed)
       << " depth_diff=" << msgs_depth_diff.load(std::memory_order_relaxed)
       << " depth5=" << msgs_depth5.load(std::memory_order_relaxed)
       << " trade=" << msgs_trade.load(std::memory_order_relaxed)
       << " parse_err=" << parse_errors.load(std::memory_order_relaxed)
       << " seq_gaps=" << seq_gaps.load(std::memory_order_relaxed)
       << " reconnects=" << reconnects.load(std::memory_order_relaxed)
       << " rows_market=" << rows_market.load(std::memory_order_relaxed)
       << " rows_lob=" << rows_lob.load(std::memory_order_relaxed);
    return os.str();
}

} // namespace blc
