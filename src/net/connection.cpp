#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include "rtf/net/connection.hpp"

#include <algorithm>
#include <array>

namespace rtf {

// ── Constructor ───────────────────────────────────────────────────────────────

Connection::Connection(Socket sock, ConnectionId id)
    : socket_(std::move(sock))
    , id_(id)
{}

// ── Accessors ─────────────────────────────────────────────────────────────────

ConnectionId Connection::id() const noexcept { return id_; }

bool Connection::alive() const noexcept {
    return alive_.load(std::memory_order_acquire);
}

SOCKET Connection::raw_socket() const noexcept {
    return socket_.raw();
}

void Connection::close() noexcept {
    alive_.store(false, std::memory_order_release);
    socket_.close();
}

// ── receive ───────────────────────────────────────────────────────────────────

std::vector<Message> Connection::receive() {
    std::vector<Message> out;

    // Read as much as available into a temporary buffer.
    std::array<char, 4096> tmp{};
    for (;;) {
        const int n = ::recv(socket_.raw(),
                             tmp.data(),
                             static_cast<int>(tmp.size()),
                             0);
        if (n > 0) {
            const auto* src = reinterpret_cast<const std::byte*>(tmp.data());
            recv_buf_.insert(recv_buf_.end(), src, src + n);
        } else if (n == 0) {
            // Peer closed the connection gracefully.
            close();
            return out;
        } else {
            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS) {
                break; // no more data right now
            }
            // Real error.
            close();
            return out;
        }
    }

    // Parse complete messages from recv_buf_.
    size_t offset = 0;
    while (offset < recv_buf_.size()) {
        std::span<const std::byte> view{recv_buf_.data() + offset,
                                        recv_buf_.size() - offset};
        size_t consumed = 0;
        auto msg = Message::deserialize(view, consumed);
        if (!msg) break; // need more data

        out.push_back(std::move(*msg));
        offset += consumed;
    }

    // Remove consumed bytes from the front.
    if (offset > 0)
        recv_buf_.erase(recv_buf_.begin(),
                        recv_buf_.begin() + static_cast<std::ptrdiff_t>(offset));

    return out;
}

// ── send ──────────────────────────────────────────────────────────────────────

void Connection::send(const Message& msg) {
    auto bytes = msg.serialize();
    std::lock_guard lk(send_mutex_);
    send_buf_.insert(send_buf_.end(), bytes.begin(), bytes.end());
}

// ── flush ─────────────────────────────────────────────────────────────────────

void Connection::flush() {
    // Swap out the buffer under the lock to minimise contention.
    std::vector<std::byte> local;
    {
        std::lock_guard lk(send_mutex_);
        local.swap(send_buf_);
    }

    if (local.empty()) return;

    size_t sent = 0;
    while (sent < local.size()) {
        const int n = ::send(socket_.raw(),
                             reinterpret_cast<const char*>(local.data() + sent),
                             static_cast<int>(local.size() - sent),
                             0);
        if (n == SOCKET_ERROR) {
            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS) {
                // Put unsent bytes back.
                std::lock_guard lk(send_mutex_);
                send_buf_.insert(send_buf_.begin(),
                                 local.begin() + static_cast<std::ptrdiff_t>(sent),
                                 local.end());
            } else {
                close();
            }
            return;
        }
        sent += static_cast<size_t>(n);
    }
}

} // namespace rtf
