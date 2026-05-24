#include "lob_writer.hpp"
#include "metrics.hpp"
#include <stdexcept>
#include <sstream>

namespace blc {

// Exact header from spec (one line):
// tsec,tnsec,seqNo,id,type,side,bid0..bid4,bid_size0..bid_size4,ask0..ask4,ask_size0..ask_size4
static constexpr const char* LOB_HEADER =
    "tsec,tnsec,seqNo,id,type,side,"
    "bid0,bid1,bid2,bid3,bid4,"
    "bid_size0,bid_size1,bid_size2,bid_size3,bid_size4,"
    "ask0,ask1,ask2,ask3,ask4,"
    "ask_size0,ask_size1,ask_size2,ask_size3,ask_size4\n";

LobWriter::LobWriter(const std::string& output_dir,
                     const std::string& venue,
                     const std::string& symbol,
                     const std::string& date_utc,
                     int32_t            instrument_id)
    : instrument_id_(instrument_id)
{
    std::ostringstream p;
    p << output_dir << "/market_data_" << venue << "_" << symbol
      << "_" << date_utc << "_orderbook.csv";
    path_ = p.str();

    file_.open(path_, std::ios::out | std::ios::trunc);
    if (!file_) throw std::runtime_error("Cannot open LOB file: " + path_);

    file_ << LOB_HEADER;
}

LobWriter::~LobWriter() {
    if (file_.is_open()) file_.flush();
}

void LobWriter::write(const Timestamp& ts,
                      uint64_t         seq_no,
                      char             type_char,
                      char             side_char,
                      const TopOfBook& tob)
{
    file_ << ts.tsec  << ','
          << ts.tnsec << ','
          << seq_no   << ','
          << instrument_id_ << ','
          << type_char << ','
          << side_char << ',';

    for (int i = 0; i < TopOfBook::LEVELS; ++i) {
        file_ << tob.bids[i];
        if (i < TopOfBook::LEVELS - 1) file_ << ',';
    }
    file_ << ',';
    for (int i = 0; i < TopOfBook::LEVELS; ++i) {
        file_ << tob.bid_sizes[i];
        if (i < TopOfBook::LEVELS - 1) file_ << ',';
    }
    file_ << ',';
    for (int i = 0; i < TopOfBook::LEVELS; ++i) {
        file_ << tob.asks[i];
        if (i < TopOfBook::LEVELS - 1) file_ << ',';
    }
    file_ << ',';
    for (int i = 0; i < TopOfBook::LEVELS; ++i) {
        file_ << tob.ask_sizes[i];
        if (i < TopOfBook::LEVELS - 1) file_ << ',';
    }
    file_ << '\n';

    g_metrics.rows_lob.fetch_add(1, std::memory_order_relaxed);
}

void LobWriter::flush() {
    file_.flush();
}

} // namespace blc
