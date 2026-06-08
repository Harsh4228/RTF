#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include "rtf/net/server.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace rtf {

// ── Constructor / Destructor ──────────────────────────────────────────────────

Server::Server(ServerConfig cfg)
    : cfg_(cfg)
    , pool_(cfg.thread_pool_size ? cfg.thread_pool_size : 1)
{}

Server::~Server() {
    stop();
}

// ── Handler registration ──────────────────────────────────────────────────────

void Server::on_connect   (ConnectHandler    h) { on_connect_    = std::move(h); }
void Server::on_disconnect(DisconnectHandler h) { on_disconnect_ = std::move(h); }
void Server::on_message   (MessageHandler    h) { on_message_    = std::move(h); }

// ── start / stop ──────────────────────────────────────────────────────────────

void Server::start() {
    // Ensure WSA is up.
    Socket::wsa_init();

    // Create the listening socket.
    SOCKET raw = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (raw == INVALID_SOCKET)
        throw std::runtime_error("socket() failed: " +
                                 std::to_string(WSAGetLastError()));

    listen_sock_ = Socket(raw);

    // Allow port reuse.
    int opt = 1;
    ::setsockopt(listen_sock_.raw(), SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(cfg_.port);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (::bind(listen_sock_.raw(),
               reinterpret_cast<sockaddr*>(&addr),
               sizeof(addr)) == SOCKET_ERROR)
        throw std::runtime_error("bind() failed: " +
                                 std::to_string(WSAGetLastError()));

    if (::listen(listen_sock_.raw(),
                 static_cast<int>(cfg_.backlog)) == SOCKET_ERROR)
        throw std::runtime_error("listen() failed: " +
                                 std::to_string(WSAGetLastError()));

    listen_sock_.set_nonblocking(true);

    running_.store(true, std::memory_order_release);
    io_loop();
}

void Server::stop() {
    running_.store(false, std::memory_order_release);
    listen_sock_.close();
}

// ── Private helpers ───────────────────────────────────────────────────────────

void Server::accept_new() {
    for (;;) {
        sockaddr_in client_addr{};
        int         addr_len = sizeof(client_addr);

        SOCKET client_raw = ::accept(
            listen_sock_.raw(),
            reinterpret_cast<sockaddr*>(&client_addr),
            &addr_len);

        if (client_raw == INVALID_SOCKET) {
            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            // Other errors: just stop accepting this iteration.
            break;
        }

        Socket sock(client_raw);
        sock.set_nonblocking(true);

        const ConnectionId cid = next_id_.fetch_add(1, std::memory_order_relaxed);
        auto conn = std::make_shared<Connection>(std::move(sock), cid);

        {
            std::lock_guard lk(conn_mutex_);
            connections_.emplace(cid, conn);
        }

        if (on_connect_) {
            // Fire on the thread pool to avoid blocking the I/O loop.
            pool_.enqueue([this, conn]() {
                on_connect_(conn);
            });
        }
    }
}

void Server::remove_connection(ConnectionId cid) {
    std::shared_ptr<Connection> conn;
    {
        std::lock_guard lk(conn_mutex_);
        auto it = connections_.find(cid);
        if (it != connections_.end()) {
            conn = it->second;
            connections_.erase(it);
        }
    }
    if (conn) conn->close();
    if (on_disconnect_) {
        pool_.enqueue([this, cid]() {
            on_disconnect_(cid);
        });
    }
}

void Server::io_loop() {
    while (running_.load(std::memory_order_acquire)) {
        // ── Build WSAPOLLFD array ────────────────────────────────────────────
        std::vector<WSAPOLLFD>                   fds;
        std::vector<std::shared_ptr<Connection>> fd_conns; // parallel to fds

        // Slot 0: listening socket
        {
            WSAPOLLFD pfd{};
            pfd.fd      = listen_sock_.raw();
            pfd.events  = POLLRDNORM;
            fds.push_back(pfd);
            fd_conns.push_back(nullptr); // sentinel for listen socket
        }

        // Remaining slots: active connections
        {
            std::lock_guard lk(conn_mutex_);
            for (auto& [cid, conn] : connections_) {
                if (!conn->alive()) continue;
                WSAPOLLFD pfd{};
                pfd.fd     = conn->raw_socket();
                pfd.events = POLLRDNORM | POLLWRNORM;
                fds.push_back(pfd);
                fd_conns.push_back(conn);
            }
        }

        // ── Poll ─────────────────────────────────────────────────────────────
        const int rc = WSAPoll(fds.data(),
                               static_cast<ULONG>(fds.size()),
                               10 /*ms timeout*/);

        if (rc == SOCKET_ERROR) {
            // If the listening socket was closed by stop(), bail out cleanly.
            if (!running_.load(std::memory_order_acquire)) break;
            continue;
        }

        if (rc == 0) continue; // timeout — no events

        // ── Dispatch events ──────────────────────────────────────────────────
        for (size_t i = 0; i < fds.size(); ++i) {
            const auto& pfd  = fds[i];
            if (pfd.revents == 0) continue;

            // ── Listening socket ──────────────────────────────────────────
            if (i == 0) {
                if (pfd.revents & POLLRDNORM) {
                    accept_new();
                }
                continue;
            }

            // ── Client connection ─────────────────────────────────────────
            auto& conn = fd_conns[i];
            if (!conn) continue;

            const bool has_error  = (pfd.revents & (POLLERR | POLLHUP)) != 0;
            const bool is_readable = (pfd.revents & POLLRDNORM) != 0;
            const bool is_writable = (pfd.revents & POLLWRNORM) != 0;

            if (is_readable || has_error) {
                auto messages = conn->receive();

                if (!conn->alive()) {
                    // Connection was closed during receive.
                    remove_connection(conn->id());
                    continue;
                }

                for (auto& msg : messages) {
                    if (on_message_) {
                        pool_.enqueue([this,
                                       conn_cap = conn,
                                       msg_cap  = std::move(msg)]() mutable {
                            on_message_(conn_cap, std::move(msg_cap));
                        });
                    }
                }
            }

            if (is_writable && conn->alive()) {
                conn->flush();
                if (!conn->alive()) {
                    remove_connection(conn->id());
                }
            }
        }

        // Sweep dead connections that may have been closed outside I/O thread.
        std::vector<ConnectionId> to_remove;
        {
            std::lock_guard lk(conn_mutex_);
            for (auto& [cid, conn] : connections_) {
                if (!conn->alive()) to_remove.push_back(cid);
            }
        }
        for (auto cid : to_remove) remove_connection(cid);
    }

    // Clean up all connections on exit.
    std::unordered_map<ConnectionId, std::shared_ptr<Connection>> remaining;
    {
        std::lock_guard lk(conn_mutex_);
        remaining.swap(connections_);
    }
    for (auto& [cid, conn] : remaining) {
        conn->close();
        if (on_disconnect_) on_disconnect_(cid);
    }
}

} // namespace rtf
