#include "market_data_writer.hpp"
#include "metrics.hpp"
#include <stdexcept>
#include <sstream>

namespace blc {

MarketDataWriter::MarketDataWriter(const std::string& output_dir,
                                   const std::string& venue,
                                   const std::string& symbol,
                                   const std::string& date_utc)
{
    // Build path: market_data_<venue>_<SYMBOL>_<date>.csv
    std::ostringstream p;
    p << output_dir << "/market_data_" << venue << "_" << symbol << "_" << date_utc << ".csv";
    path_ = p.str();

    file_.open(path_, std::ios::out | std::ios::trunc);
    if (!file_) throw std::runtime_error("Cannot open market data file: " + path_);

    // Header — order fixed per spec
    file_ << "recv_tsec,recv_tnsec,venue,stream_kind,shard_id,conn_epoch,"
             "conn_seq,symbol,payload_json\n";
}

MarketDataWriter::~MarketDataWriter() {
    if (file_.is_open()) file_.flush();
}

void MarketDataWriter::write(const MarketMessage& msg) {
    file_ << msg.recv_ts.tsec  << ','
          << msg.recv_ts.tnsec << ','
          << msg.venue         << ','
          << stream_kind_str(msg.stream_kind) << ','
          << msg.shard_id      << ','
          << msg.conn_epoch    << ','
          << msg.conn_seq      << ','
          << msg.symbol        << ','
          << csv_escape(msg.payload_json) << '\n';

    g_metrics.rows_market.fetch_add(1, std::memory_order_relaxed);
}

void MarketDataWriter::flush() {
    file_.flush();
}

// RFC 4180: if field contains comma, double-quote, or newline → wrap in "..." 
// and escape internal " as "".
std::string MarketDataWriter::csv_escape(const std::string& s) {
    bool needs_quote = false;
    for (char c : s) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quote = true;
            break;
        }
    }
    if (!needs_quote) return s;

    std::string out;
    out.reserve(s.size() + 4);
    out.push_back('"');
    for (char c : s) {
        if (c == '"') out.push_back('"'); // escape internal quote
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

} // namespace blc
