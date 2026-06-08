#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include "rtf/core/non_copyable.hpp"
#include "rtf/core/thread_pool.hpp"
#include "rtf/net/socket.hpp"
#include "rtf/http/http_router.hpp"

#include <atomic>
#include <string>
#include <string_view>
#include <thread>

namespace rtf {

struct HttpConfig {
    uint16_t    port             = 8080;
    size_t      thread_pool_size = std::thread::hardware_concurrency();
    size_t      max_request_size = 8u * 1024u * 1024u;   // 8 MB
    bool        cors_enabled     = false;
    std::string cors_origin      = "*";
};

class HttpServer : public NonCopyable {
public:
    explicit HttpServer(HttpConfig cfg = {});
    ~HttpServer();

    // ── Route registration — delegates to internal HttpRouter ─────────────────

    void get  (std::string_view path, HttpRouter::Handler h);
    void post (std::string_view path, HttpRouter::Handler h);
    void put  (std::string_view path, HttpRouter::Handler h);
    void del  (std::string_view path, HttpRouter::Handler h);
    void patch(std::string_view path, HttpRouter::Handler h);

    /// Register a global middleware.
    void use(HttpRouter::Middleware m);

    // ── Lifecycle ─────────────────────────────────────────────────────────────

    /// Blocking — runs until stop() is called from another thread.
    void listen(uint16_t port);
    void listen();   // uses cfg_.port

    /// Signal the server to stop accepting connections and return from listen().
    void stop();

private:
    void io_loop();
    void handle_connection(SOCKET client_sock);

    HttpConfig        cfg_;
    Socket            listen_sock_;
    HttpRouter        router_;
    ThreadPool        pool_;
    std::atomic<bool> running_{false};
};

} // namespace rtf
