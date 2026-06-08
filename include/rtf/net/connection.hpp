#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "rtf/core/non_copyable.hpp"
#include "rtf/net/socket.hpp"
#include "rtf/protocol/message.hpp"

namespace rtf {

using ConnectionId = uint64_t;

/// Represents a single connected client.
/// All public methods are thread-safe unless documented otherwise.
class Connection : public NonCopyable {
public:
    Connection(Socket sock, ConnectionId id);

    [[nodiscard]] ConnectionId id()    const noexcept;
    [[nodiscard]] bool         alive() const noexcept;

    void close() noexcept;

    // ── I/O (called by Server's I/O thread) ───────────────────────────────────

    /// Drains data available on the socket and returns any fully-assembled
    /// Messages.  Marks the connection dead on error / peer close.
    std::vector<Message> receive();

    /// Thread-safe: serialises `msg` and appends it to the outgoing buffer.
    void send(const Message& msg);

    /// Flush the outgoing buffer to the socket.  Called by the I/O thread.
    void flush();

    [[nodiscard]] SOCKET raw_socket() const noexcept;

private:
    Socket                 socket_;
    ConnectionId           id_;
    std::atomic<bool>      alive_{true};

    // Receive side — only touched by the I/O thread, no lock needed.
    std::vector<std::byte> recv_buf_;

    // Send side — written by any thread, drained by the I/O thread.
    std::mutex             send_mutex_;
    std::vector<std::byte> send_buf_;
};

} // namespace rtf
