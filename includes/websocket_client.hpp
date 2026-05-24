#pragma once
#include "types.hpp"
#include "config.hpp"
#include <functional>
#include <string>
#include <atomic>
#include <thread>
#include <memory>

// Forward declarations for Boost.Beast types
namespace boost { namespace asio { class io_context; } }

namespace blc {

// Callback: called on each fully-parsed message (from the network thread).
// Ownership: the string_view is valid only during the callback.
using MessageCb = std::function<void(const MarketMessage&)>;

// Simple reconnecting WebSocket client over TLS.
// Runs its own io_context thread. Calls MessageCb on each message.
//
// Design:
//   - Single network thread (io_context::run).
//   - Parses envelope (stream name → StreamKind + symbol) here.
//   - Passes raw inner payload to callback for LOB + CSV work.
//   - On disconnect: increments conn_epoch, reconnects with exponential backoff.
//
// Thread safety: MessageCb is called from the network thread.
// The caller must ensure the callback is thread-safe or dispatch to another queue.
class WebSocketClient {
public:
    WebSocketClient(const Config& cfg, uint32_t shard_id, MessageCb cb);
    ~WebSocketClient();

    void start();   // Launches io thread, returns immediately.
    void stop();    // Signals stop, joins io thread.

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace blc
