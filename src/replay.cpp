#include "replay.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <charconv>

namespace blc {

// Parse a single CSV field (handles RFC 4180 quoted fields)
static std::string parse_csv_field(const std::string& line, size_t& pos) {
    if (pos >= line.size()) return {};

    if (line[pos] == '"') {
        // Quoted field
        ++pos;
        std::string out;
        while (pos < line.size()) {
            if (line[pos] == '"') {
                ++pos;
                if (pos < line.size() && line[pos] == '"') {
                    out += '"'; ++pos; // escaped quote
                } else {
                    break; // end of quoted field
                }
            } else {
                out += line[pos++];
            }
        }
        if (pos < line.size() && line[pos] == ',') ++pos;
        return out;
    } else {
        auto end = line.find(',', pos);
        if (end == std::string::npos) end = line.size();
        std::string out = line.substr(pos, end - pos);
        pos = (end == line.size()) ? end : end + 1;
        return out;
    }
}

void run_replay(const Config& cfg,
                const std::function<void(const MarketMessage&)>& cb)
{
    std::ifstream f(cfg.replay_file);
    if (!f) throw std::runtime_error("Cannot open replay file: " + cfg.replay_file);

    std::string line;
    // Skip header
    if (!std::getline(f, line)) throw std::runtime_error("Empty replay file");

    uint64_t row = 0;
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        ++row;

        size_t pos = 0;
        auto f0 = parse_csv_field(line, pos); // recv_tsec
        auto f1 = parse_csv_field(line, pos); // recv_tnsec
        auto f2 = parse_csv_field(line, pos); // venue
        auto f3 = parse_csv_field(line, pos); // stream_kind
        auto f4 = parse_csv_field(line, pos); // shard_id
        auto f5 = parse_csv_field(line, pos); // conn_epoch
        auto f6 = parse_csv_field(line, pos); // conn_seq
        auto f7 = parse_csv_field(line, pos); // symbol
        auto f8 = parse_csv_field(line, pos); // payload_json

        MarketMessage msg;

        // recv_ts
        try {
            msg.recv_ts.tsec  = std::stoll(f0);
            msg.recv_ts.tnsec = std::stoi(f1);
        } catch (...) {
            std::cerr << "[replay] Bad timestamp at row " << row << ", skipping\n";
            continue;
        }

        msg.venue = f2;

        // stream_kind
        if      (f3 == "depth_diff") msg.stream_kind = StreamKind::DepthDiff;
        else if (f3 == "depth5")     msg.stream_kind = StreamKind::Depth5;
        else if (f3 == "trade")      msg.stream_kind = StreamKind::Trade;
        else {
            std::cerr << "[replay] Unknown stream_kind '" << f3 << "' at row " << row << "\n";
            continue;
        }

        try {
            msg.shard_id   = static_cast<uint32_t>(std::stoul(f4));
            msg.conn_epoch = static_cast<uint32_t>(std::stoul(f5));
            msg.conn_seq   = std::stoull(f6);
        } catch (...) {
            std::cerr << "[replay] Bad shard/epoch/seq at row " << row << ", skipping\n";
            continue;
        }

        msg.symbol       = f7;
        msg.payload_json = f8;

        cb(msg);
    }

    std::cout << "[replay] Done. Replayed " << row << " rows from " << cfg.replay_file << "\n";
}

} // namespace blc
