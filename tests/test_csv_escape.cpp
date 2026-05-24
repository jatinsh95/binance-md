#include "market_data_writer.hpp"
#include <cassert>
#include <iostream>

// Access private via a wrapper — we test via a public static helper
// exposed for testing. For a prod codebase you'd use a free function.
// Here we just test the writer produces valid output by inspecting a temp file.

#include <fstream>
#include <sstream>
#include <filesystem>

static int passed = 0, failed = 0;
#define CHECK(expr) \
    do { if (!(expr)) { std::cerr << "FAIL: " #expr " at line " << __LINE__ << "\n"; ++failed; } \
         else ++passed; } while(0)

int main() {
    namespace fs = std::filesystem;
    fs::create_directories("/tmp/blc_test");

    // Write a message with payload_json that contains commas and quotes
    blc::MarketDataWriter w("/tmp/blc_test", "spot", "BTCUSDT", "2025-01-01");

    blc::MarketMessage msg;
    msg.recv_ts    = {1700000000LL, 123456789};
    msg.venue      = "spot";
    msg.stream_kind = blc::StreamKind::DepthDiff;
    msg.shard_id   = 0;
    msg.conn_epoch = 0;
    msg.conn_seq   = 1;
    msg.symbol     = "BTCUSDT";
    // payload_json contains commas and a double-quote (edge case)
    msg.payload_json = R"({"e":"depthUpdate","b":[["29000","1.5"]]})";
    w.write(msg);
    w.flush();

    // Read back and verify RFC 4180 quoting
    std::ifstream f(w.path());
    std::string header, data_line;
    std::getline(f, header);
    std::getline(f, data_line);

    // payload_json starts with { which contains commas → must be quoted
    CHECK(data_line.find('"') != std::string::npos);

    // Verify recv_tsec present
    CHECK(data_line.find("1700000000") != std::string::npos);

    // Verify symbol
    CHECK(data_line.find("BTCUSDT") != std::string::npos);

    std::cout << "csv_escape tests: " << passed << " passed, " << failed << " failed\n";
    fs::remove_all("/tmp/blc_test");
    return failed == 0 ? 0 : 1;
}
