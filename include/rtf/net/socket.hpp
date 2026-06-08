#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include "rtf/core/non_copyable.hpp"

namespace rtf {

/// RAII wrapper around a WinSock2 SOCKET handle.
/// Move-only; copying is disabled via NonCopyable.
class Socket : public NonCopyable {
public:
    /// Constructs an invalid (INVALID_SOCKET) socket.
    Socket() noexcept;

    /// Takes ownership of an existing raw socket handle.
    explicit Socket(SOCKET raw) noexcept;

    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    ~Socket();

    /// Returns true when the handle is valid (not INVALID_SOCKET).
    [[nodiscard]] bool   valid()      const noexcept;

    /// Returns the raw SOCKET handle.
    [[nodiscard]] SOCKET raw()        const noexcept;

    /// Closes the socket if valid.
    void close() noexcept;

    /// Puts the socket into non-blocking (true) or blocking (false) mode.
    void set_nonblocking(bool enable);

    // ── WSA lifecycle ─────────────────────────────────────────────────────────

    /// Call once at program start before any socket operation.
    static void wsa_init();

    /// Call once at program end (optional; process exit cleans up anyway).
    static void wsa_cleanup();

private:
    SOCKET socket_{INVALID_SOCKET};
};

} // namespace rtf
