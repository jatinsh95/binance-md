#include "websocket_client.hpp"
#include "metrics.hpp"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <chrono>
#include <iostream>
#include <sstream>
#include <thread>
#include <cassert>

namespace beast = boost::beast;
namespace http  = beast::http;
namespace ws    = beast::websocket;
namespace net   = boost::asio;
namespace ssl   = boost::asio::ssl;
using tcp       = net::ip::tcp;

namespace blc {

// ---- URL construction ---------------------------------------------------

static std::pair<std::string,std::string> build_url(const Config& cfg) {
    // host and path for combined stream
    std::string host, path;
    if (cfg.venue == Venue::Spot) {
        host = "stream.binance.com";
        path = "/stream?streams=";
    } else {
        host = "fstream.binance.com";
        path = "/public/stream?streams=";
    }

    // streams: <symbol>@depth@100ms/<symbol>@depth5@100ms/<symbol>@trade
    bool first = true;
    for (const auto& sym : cfg.symbols) {
        std::string sl = sym;
        std::transform(sl.begin(), sl.end(), sl.begin(), ::tolower);
        if (!first) path += '/';
        path += sl + "@depth@100ms/" + sl + "@depth5@100ms/" + sl + "@trade";
        first = false;
    }

    return {host, path};
}

// ---- Stream name parsing ------------------------------------------------

// "btcusdt@depth@100ms"  → DepthDiff, "BTCUSDT"
// "btcusdt@depth5@100ms" → Depth5,    "BTCUSDT"
// "btcusdt@trade"        → Trade,     "BTCUSDT"
static bool parse_stream_name(const std::string& name,
                               StreamKind& kind, std::string& symbol)
{
    auto at = name.find('@');
    if (at == std::string::npos) return false;
    symbol = name.substr(0, at);
    std::transform(symbol.begin(), symbol.end(), symbol.begin(), ::toupper);

    auto suffix = name.substr(at + 1);
    if (suffix.rfind("depth@", 0) == 0 || suffix == "depth") {
        kind = StreamKind::DepthDiff;
    } else if (suffix.rfind("depth5", 0) == 0) {
        kind = StreamKind::Depth5;
    } else if (suffix.rfind("trade", 0) == 0) {
        kind = StreamKind::Trade;
    } else {
        return false;
    }
    return true;
}

// ---- Extract inner data object from combined stream envelope -----------
// Envelope: {"stream":"btcusdt@depth@100ms","data":{...}}
// Returns the "data" value as a string.
static std::string extract_data_payload(const std::string& msg, std::string& stream_name) {
    // Find "stream":"VALUE"
    auto sp = msg.find("\"stream\"");
    if (sp != std::string::npos) {
        auto q1 = msg.find('"', sp + 8);
        if (q1 != std::string::npos) {
            ++q1;
            auto q2 = msg.find('"', q1);
            if (q2 != std::string::npos) stream_name = msg.substr(q1, q2 - q1);
        }
    }
    // Find "data":{...} — grab from '{' to matching '}'
    auto dp = msg.find("\"data\"");
    if (dp == std::string::npos) return msg; // not a combined stream frame
    auto start = msg.find('{', dp + 6);
    if (start == std::string::npos) {
        // could be an array or primitive
        start = msg.find('[', dp + 6);
        if (start == std::string::npos) return msg;
        // find matching ']'
        int depth = 0; size_t pos = start;
        for (; pos < msg.size(); ++pos) {
            if (msg[pos] == '[') ++depth;
            else if (msg[pos] == ']') { if (--depth == 0) break; }
        }
        return msg.substr(start, pos - start + 1);
    }
    // find matching '}'
    int depth = 0; size_t pos = start;
    for (; pos < msg.size(); ++pos) {
        if (msg[pos] == '{') ++depth;
        else if (msg[pos] == '}') { if (--depth == 0) break; }
    }
    return msg.substr(start, pos - start + 1);
}

// ---- Timestamp ----------------------------------------------------------

static Timestamp now_ts() {
    auto tp = std::chrono::system_clock::now();
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                  tp.time_since_epoch()).count();
    Timestamp t;
    t.tsec  = static_cast<int64_t>(ns / 1'000'000'000LL);
    t.tnsec = static_cast<int32_t>(ns % 1'000'000'000LL);
    return t;
}

// ---- Impl ---------------------------------------------------------------

struct WebSocketClient::Impl {
    Config     cfg;
    uint32_t   shard_id;
    MessageCb  cb;
    uint32_t   conn_epoch = 0;
    uint64_t   conn_seq   = 0;

    net::io_context              ioc;
    std::thread                  io_thread;
    std::atomic<bool>            running{false};

    Impl(const Config& c, uint32_t sid, MessageCb callback)
        : cfg(c), shard_id(sid), cb(std::move(callback)) {}

    void run() {
        // Reconnect loop with exponential back-off
        while (running.load()) {
            try {
                connect_and_read();
            } catch (const std::exception& e) {
                if (!running.load()) break;
                std::cerr << "[ws] Error: " << e.what()
                          << " — reconnecting (epoch=" << conn_epoch << ")\n";
                g_metrics.reconnects.fetch_add(1, std::memory_order_relaxed);
            }
            if (!running.load()) break;
            ++conn_epoch;
            conn_seq = 0;
            // Back-off: 1s, cap at 30s
            auto delay = std::min(30u, 1u << std::min(conn_epoch, 5u));
            std::this_thread::sleep_for(std::chrono::seconds(delay));
        }
    }

    void connect_and_read() {
        auto [host, path] = build_url(cfg);
        const std::string port = "443";

        ssl::context ssl_ctx{ssl::context::tlsv12_client};
        ssl_ctx.set_default_verify_paths();
        ssl_ctx.set_verify_mode(ssl::verify_peer);

        tcp::resolver resolver(ioc);
        auto results = resolver.resolve(host, port);

        beast::ssl_stream<beast::tcp_stream> stream(ioc, ssl_ctx);

        // SNI
        if (!SSL_set_tlsext_host_name(stream.native_handle(), host.c_str()))
            throw std::runtime_error("SNI failed");

        beast::get_lowest_layer(stream).connect(results);
        stream.handshake(ssl::stream_base::client);

        ws::stream<beast::ssl_stream<beast::tcp_stream>> wss(std::move(stream));
        wss.set_option(ws::stream_base::decorator([](ws::request_type& req) {
            req.set(http::field::user_agent, "binance-lob-capture/1.0");
        }));
        wss.handshake(host, path);

        // Read loop
        beast::flat_buffer buf;
        buf.reserve(64 * 1024); // pre-reserve to avoid realloc on typical messages

        while (running.load()) {
            wss.read(buf);
            auto ts = now_ts();

            std::string raw(beast::buffers_to_string(buf.data()));
            buf.consume(buf.size());

            process_message(raw, ts);
        }

        beast::error_code ec;
        wss.close(ws::close_code::normal, ec);
    }

    void process_message(const std::string& raw, const Timestamp& ts) {
        std::string stream_name;
        std::string payload = extract_data_payload(raw, stream_name);

        if (stream_name.empty()) {
            // Could be a ping/pong or subscription ack; ignore.
            return;
        }

        StreamKind kind;
        std::string symbol;
        if (!parse_stream_name(stream_name, kind, symbol)) {
            g_metrics.parse_errors.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        MarketMessage msg;
        msg.recv_ts    = ts;
        msg.venue      = cfg.venue_str();
        msg.stream_kind = kind;
        msg.shard_id   = shard_id;
        msg.conn_epoch = conn_epoch;
        msg.conn_seq   = ++conn_seq;
        msg.symbol     = std::move(symbol);
        msg.payload_json = std::move(payload);

        g_metrics.msgs_received.fetch_add(1, std::memory_order_relaxed);
        cb(msg);
    }
};

WebSocketClient::WebSocketClient(const Config& cfg, uint32_t shard_id, MessageCb cb)
    : impl_(std::make_unique<Impl>(cfg, shard_id, std::move(cb))) {}

WebSocketClient::~WebSocketClient() { stop(); }

void WebSocketClient::start() {
    impl_->running = true;
    impl_->io_thread = std::thread([this]{ impl_->run(); });
}

void WebSocketClient::stop() {
    if (impl_->running.exchange(false)) {
        impl_->ioc.stop();
        if (impl_->io_thread.joinable()) impl_->io_thread.join();
    }
}

} // namespace blc
