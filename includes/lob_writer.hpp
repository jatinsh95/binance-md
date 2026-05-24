#pragma once
#include "types.hpp"
#include <fstream>
#include <string>

namespace blc {

// Writes market_data_<venue>_<SYMBOL>_<date>_orderbook.csv
// One row per order book snapshot emission.
class LobWriter {
public:
    LobWriter(const std::string& output_dir,
              const std::string& venue,
              const std::string& symbol,
              const std::string& date_utc,
              int32_t            instrument_id);
    ~LobWriter();

    void write(const Timestamp& ts,
               uint64_t         seq_no,
               char             type_char,
               char             side_char,
               const TopOfBook& tob);

    void flush();
    const std::string& path() const { return path_; }

private:
    std::string   path_;
    std::ofstream file_;
    int32_t       instrument_id_;
};

} // namespace blc
