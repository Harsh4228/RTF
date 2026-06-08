#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "rtf/core/non_copyable.hpp"
#include "rtf/core/thread_pool.hpp"
#include "rtf/net/connection.hpp"
#include "rtf/net/socket.hpp"
#include "rtf/protocol/message.hpp"

namespace rtf {

struct ServerConfig {
    uint16_t port             = 8080;
    size_t   backlog          = 128;
    size_t   thread_pool_size = std::thread::hardware_concurrency();
};

/// Async TCP server built on WSAPoll.
/// Register callbacks via on_connect / on_disconnect / on_message, then call
/// start() which blocks until stop() is called from another thread.
class Server : public NonCopyable {
public:
    using ConnectHandler    = std::function<void(std::shared_ptr<Connection>)>;
    using DisconnectHandler = std::function<void(ConnectionId)>;
    using MessageHandler    = std::function<void(std::shared_ptr<Connection>, Message)>;

    explicit Server(ServerConfig cfg = {});
    ~Server();

    void on_connect   (ConnectHandler    h);
    void on_disconnect(DisconnectHandler h);
    void on_message   (MessageHandler    h);

    /// Blocks the calling thread until stop() is called.
    void start();

    /// Signal the I/O loop to terminate.
    void stop();

private:
    void io_loop();
    void accept_new();
    void remove_connection(ConnectionId cid);

    ServerConfig               cfg_;
    Socket                     listen_sock_;
    std::atomic<bool>          running_{false};

    std::mutex                                                conn_mutex_;
    std::unordered_map<ConnectionId, std::shared_ptr<Connection>> connections_;
    std::atomic<ConnectionId>                                 next_id_{1};

    ThreadPool pool_;

    ConnectHandler    on_connect_;
    DisconnectHandler on_disconnect_;
    MessageHandler    on_message_;
};

} // namespace rtf
