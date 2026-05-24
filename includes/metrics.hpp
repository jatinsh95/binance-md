#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace blc {

// Simple lock-free counters for observability.
// All increments happen from the network thread; reads happen from the
// stats-dump thread (relaxed is fine for approximate monitoring).
struct Metrics {
    std::atomic<uint64_t> msgs_received   {0};
    std::atomic<uint64_t> msgs_depth_diff {0};
    std::atomic<uint64_t> msgs_depth5     {0};
    std::atomic<uint64_t> msgs_trade      {0};
    std::atomic<uint64_t> parse_errors    {0};
    std::atomic<uint64_t> seq_gaps        {0};
    std::atomic<uint64_t> reconnects      {0};
    std::atomic<uint64_t> rows_market     {0};
    std::atomic<uint64_t> rows_lob        {0};

    std::string snapshot() const;
};

extern Metrics g_metrics;

} // namespace blc
