#include "config.hpp"
#include "types.hpp"
#include "order_book.hpp"
#include "market_data_writer.hpp"
#include "lob_writer.hpp"
#include "websocket_client.hpp"
#include "metrics.hpp"
#include "replay.hpp"

#include <iostream>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <atomic>
#include <csignal>
#include <chrono>
#include <thread>
#include <filesystem>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

// ---- Signal handling ---------------------------------------------------
static std::atomic<bool> g_stop{false};

static void handle_signal(int) {
    g_stop.store(true, std::memory_order_relaxed);
}

// ---- UTC date string ---------------------------------------------------
static std::string utc_date_str() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
#ifdef _WIN32
    gmtime_s(&tm_utc, &t);
#else
    gmtime_r(&t, &tm_utc);
#endif
    std::ostringstream os;
    os << std::put_time(&tm_utc, "%Y-%m-%d");
    return os.str();
}

// ---- Instrument ID assignment ------------------------------------------
// Stable numeric ID for each symbol within the session.
// Derived as: simple hash of symbol string, modulo 2^31.
// Documented: id = (sum of ASCII values of symbol chars) % INT32_MAX
static int32_t instrument_id(const std::string& symbol) {
    int32_t id = 0;
    for (char c : symbol) id = id * 31 + static_cast<unsigned char>(c);
    if (id < 0) id = -id; // ensure non-negative
    return id;
}

// ---- Per-symbol state --------------------------------------------------
struct SymbolState {
    std::unique_ptr<blc::OrderBook>         book;
    std::unique_ptr<blc::MarketDataWriter>  md_writer;
    std::unique_ptr<blc::LobWriter>         lob_writer;
};

int main(int argc, char** argv) {
    try {
        blc::Config cfg = blc::parse_args(argc, argv);

        // Create output directory
        fs::create_directories(cfg.output_dir);

        std::string date_str = utc_date_str();

        // Build per-symbol state
        // All accessed from the message callback which may come from the
        // network thread — protected by a simple mutex since the callback
        // path is not on the critical latency path for this assignment.
        std::unordered_map<std::string, SymbolState> states;
        std::mutex states_mu;

        // Populate symbols from config (or, in replay mode, discovered from CSV)
        auto init_symbol = [&](const std::string& sym) {
            if (states.count(sym)) return;
            auto& s = states[sym];
            s.book       = std::make_unique<blc::OrderBook>(sym);
            s.md_writer  = std::make_unique<blc::MarketDataWriter>(
                               cfg.output_dir, cfg.venue_str(), sym, date_str);
            s.lob_writer = std::make_unique<blc::LobWriter>(
                               cfg.output_dir, cfg.venue_str(), sym, date_str,
                               instrument_id(sym));

            // Wire LOB snapshot callback → lob_writer
            s.book->set_snapshot_cb(
                [lw = s.lob_writer.get()](
                    const blc::Timestamp& ts, uint64_t seq,
                    char type_ch, char side_ch,
                    const blc::TopOfBook& tob)
                {
                    lw->write(ts, seq, type_ch, side_ch, tob);
                });

            std::cout << "[init] symbol=" << sym
                      << " md=" << s.md_writer->path()
                      << " lob=" << s.lob_writer->path() << "\n";
        };

        // Pre-init symbols from config (for live mode)
        if (!cfg.replay_mode) {
            for (const auto& sym : cfg.symbols) init_symbol(sym);
        }

        // ---- Message handler -------------------------------------------
        // Called from network thread (live) or main thread (replay).
        // For live mode the mutex serialises writes; a dedicated writer
        // thread with an SPSC queue would be the next optimisation step
        // (documented in README).
        auto handle_message = [&](const blc::MarketMessage& msg) {
            std::lock_guard<std::mutex> lk(states_mu);

            // Lazy init for replay (symbols not known upfront)
            init_symbol(msg.symbol);

            auto& s = states[msg.symbol];

            // 1. Write market data row
            s.md_writer->write(msg);

            // 2. Dispatch to LOB
            switch (msg.stream_kind) {
                case blc::StreamKind::Depth5:
                    s.book->apply_depth5(msg.payload_json, msg.recv_ts);
                    break;
                case blc::StreamKind::DepthDiff:
                    s.book->apply_depth_diff(msg.payload_json, msg.recv_ts);
                    break;
                case blc::StreamKind::Trade:
                    s.book->note_trade(msg.payload_json, msg.recv_ts);
                    break;
            }
        };

        // ---- Signal setup ----------------------------------------------
        std::signal(SIGINT,  handle_signal);
        std::signal(SIGTERM, handle_signal);

        // ---- Replay mode -----------------------------------------------
        if (cfg.replay_mode) {
            std::cout << "[mode] REPLAY from " << cfg.replay_file << "\n";
            blc::run_replay(cfg, handle_message);
            // Flush all writers
            std::lock_guard<std::mutex> lk(states_mu);
            for (auto& [sym, s] : states) {
                s.md_writer->flush();
                s.lob_writer->flush();
            }
            std::cout << "[metrics] " << blc::g_metrics.snapshot() << "\n";
            return 0;
        }

        // ---- Live mode -------------------------------------------------
        std::cout << "[mode] LIVE venue=" << cfg.venue_str()
                  << " symbols=";
        for (size_t i = 0; i < cfg.symbols.size(); ++i) {
            if (i) std::cout << ',';
            std::cout << cfg.symbols[i];
        }
        std::cout << "\n";

        blc::WebSocketClient ws_client(cfg, /*shard_id=*/0, handle_message);
        ws_client.start();

        // Metrics / flush ticker — runs on main thread
        auto start_time = std::chrono::steady_clock::now();
        while (!g_stop.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::seconds(5));

            // Check duration limit
            if (cfg.duration_s > 0) {
                auto elapsed = std::chrono::steady_clock::now() - start_time;
                if (elapsed >= std::chrono::seconds(cfg.duration_s)) {
                    std::cout << "[main] Duration limit reached\n";
                    g_stop = true;
                    break;
                }
            }

            // Flush CSVs so data is visible during long runs
            {
                std::lock_guard<std::mutex> lk(states_mu);
                for (auto& [sym, s] : states) {
                    s.md_writer->flush();
                    s.lob_writer->flush();
                }
            }

            std::cout << "[metrics] " << blc::g_metrics.snapshot() << "\n";
        }

        std::cout << "[main] Shutting down…\n";
        ws_client.stop();

        {
            std::lock_guard<std::mutex> lk(states_mu);
            for (auto& [sym, s] : states) {
                s.md_writer->flush();
                s.lob_writer->flush();
            }
        }

        std::cout << "[metrics] final: " << blc::g_metrics.snapshot() << "\n";
        return 0;

    } catch (const std::exception& ex) {
        std::cerr << "[fatal] " << ex.what() << "\n";
        return 1;
    }
}
