#pragma once
#include "types.hpp"
#include <fstream>
#include <string>

namespace blc {

// Writes market_data_<venue>_<SYMBOL>_<date>.csv
// One row per MarketMessage. Thread-safe if called from a single writer thread.
class MarketDataWriter {
public:
    MarketDataWriter(const std::string& output_dir,
                     const std::string& venue,
                     const std::string& symbol,
                     const std::string& date_utc);  // "YYYY-MM-DD"
    ~MarketDataWriter();

    void write(const MarketMessage& msg);
    void flush();

    const std::string& path() const { return path_; }

private:
    std::string  path_;
    std::ofstream file_;

    // RFC 4180: escape a field that contains comma, quote, or newline.
    static std::string csv_escape(const std::string& s);
};

} // namespace blc
