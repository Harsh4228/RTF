#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

#include "rtf/net/socket.hpp"

#include <stdexcept>
#include <string>

namespace rtf {

// ── Internal WSA guard ────────────────────────────────────────────────────────
namespace {

struct WsaGuard {
    WsaGuard() {
        WSADATA wsa{};
        const int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
        if (rc != 0)
            throw std::runtime_error("WSAStartup failed: " + std::to_string(rc));
    }
    ~WsaGuard() {
        WSACleanup();
    }
};

// Lazily initialised singleton: lives for the duration of the process.
WsaGuard& wsa_singleton() {
    static WsaGuard g;
    return g;
}

} // anonymous namespace

// ── Public static helpers ─────────────────────────────────────────────────────

void Socket::wsa_init() {
    (void)wsa_singleton(); // force initialisation
}

void Socket::wsa_cleanup() {
    // The singleton destructor handles cleanup; nothing to do here explicitly.
}

// ── Constructors / destructor ─────────────────────────────────────────────────

Socket::Socket() noexcept : socket_(INVALID_SOCKET) {}

Socket::Socket(SOCKET raw) noexcept : socket_(raw) {}

Socket::Socket(Socket&& other) noexcept
    : socket_(other.socket_)
{
    other.socket_ = INVALID_SOCKET;
}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();
        socket_       = other.socket_;
        other.socket_ = INVALID_SOCKET;
    }
    return *this;
}

Socket::~Socket() {
    close();
}

// ── Member functions ──────────────────────────────────────────────────────────

bool Socket::valid() const noexcept {
    return socket_ != INVALID_SOCKET;
}

SOCKET Socket::raw() const noexcept {
    return socket_;
}

void Socket::close() noexcept {
    if (socket_ != INVALID_SOCKET) {
        ::closesocket(socket_);
        socket_ = INVALID_SOCKET;
    }
}

void Socket::set_nonblocking(bool enable) {
    u_long mode = enable ? 1u : 0u;
    if (::ioctlsocket(socket_, FIONBIO, &mode) == SOCKET_ERROR)
        throw std::runtime_error("ioctlsocket(FIONBIO) failed: " +
                                 std::to_string(WSAGetLastError()));
}

} // namespace rtf
