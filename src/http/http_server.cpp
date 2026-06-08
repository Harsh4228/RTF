#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

#include "rtf/http/http_server.hpp"
#include "rtf/http/request.hpp"
#include "rtf/http/response.hpp"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace rtf {

// ── Constructor / Destructor ──────────────────────────────────────────────────

HttpServer::HttpServer(HttpConfig cfg)
    : cfg_(std::move(cfg))
    , pool_(cfg_.thread_pool_size)
{}

HttpServer::~HttpServer() {
    stop();
}

// ── Route registration ────────────────────────────────────────────────────────

void HttpServer::get  (std::string_view path, HttpRouter::Handler h) { router_.get  (path, std::move(h)); }
void HttpServer::post (std::string_view path, HttpRouter::Handler h) { router_.post (path, std::move(h)); }
void HttpServer::put  (std::string_view path, HttpRouter::Handler h) { router_.put  (path, std::move(h)); }
void HttpServer::del  (std::string_view path, HttpRouter::Handler h) { router_.del  (path, std::move(h)); }
void HttpServer::patch(std::string_view path, HttpRouter::Handler h) { router_.patch(path, std::move(h)); }

void HttpServer::use(HttpRouter::Middleware m) { router_.use(std::move(m)); }

// ── Listen ────────────────────────────────────────────────────────────────────

void HttpServer::listen(uint16_t port) {
    cfg_.port = port;
    listen();
}

void HttpServer::listen() {
    // Create listening socket
    SOCKET raw = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (raw == INVALID_SOCKET)
        throw std::runtime_error("socket() failed: " + std::to_string(WSAGetLastError()));

    listen_sock_ = Socket(raw);

    // Allow immediate reuse of the port
    BOOL reuse = TRUE;
    ::setsockopt(raw, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    // Bind
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(cfg_.port);

    if (::bind(raw, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
        throw std::runtime_error("bind() failed: " + std::to_string(WSAGetLastError()));

    if (::listen(raw, SOMAXCONN) == SOCKET_ERROR)
        throw std::runtime_error("listen() failed: " + std::to_string(WSAGetLastError()));

    // If CORS is enabled, register a catch-all OPTIONS handler
    if (cfg_.cors_enabled) {
        router_.options("*", [](Request&, Response& res) {
            res.no_content();
        });
    }

    running_.store(true, std::memory_order_release);
    io_loop();
}

void HttpServer::stop() {
    running_.store(false, std::memory_order_release);
    listen_sock_.close();
}

// ── io_loop ───────────────────────────────────────────────────────────────────

void HttpServer::io_loop() {
    SOCKET raw = listen_sock_.raw();

    while (running_.load(std::memory_order_acquire)) {
        // WSAPoll with 10ms timeout so stop() is noticed promptly
        WSAPOLLFD pfd{};
        pfd.fd     = raw;
        pfd.events = POLLRDNORM;

        int rc = ::WSAPoll(&pfd, 1, 10 /*ms*/);
        if (rc == SOCKET_ERROR) {
            if (!running_.load(std::memory_order_acquire)) break;
            // Transient error — keep going
            continue;
        }
        if (rc == 0) continue; // timeout

        if (!(pfd.revents & POLLRDNORM)) continue;

        // Accept all pending connections
        while (true) {
            sockaddr_in client_addr{};
            int addr_len = static_cast<int>(sizeof(client_addr));
            SOCKET client = ::accept(raw,
                                     reinterpret_cast<sockaddr*>(&client_addr),
                                     &addr_len);
            if (client == INVALID_SOCKET) {
                int err = WSAGetLastError();
                // WSAEWOULDBLOCK means no more pending connections
                if (err == WSAEWOULDBLOCK || err == WSAECONNRESET)
                    break;
                if (!running_.load(std::memory_order_acquire))
                    break;
                break;
            }

            // Dispatch to thread pool
            pool_.enqueue([this, client] {
                handle_connection(client);
            });
        }
    }
}

// ── handle_connection ─────────────────────────────────────────────────────────

void HttpServer::handle_connection(SOCKET client_sock) {
    // Set 30-second receive and send timeouts
    DWORD timeout_ms = 30000;
    ::setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    ::setsockopt(client_sock, SOL_SOCKET, SO_SNDTIMEO,
                 reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    std::string buffer;
    buffer.reserve(4096);

    bool keep_alive = true;

    while (keep_alive) {
        // ── Read until we have the full headers ───────────────────────────────
        const std::string header_terminator = "\r\n\r\n";
        bool headers_complete = false;

        while (true) {
            if (buffer.size() > cfg_.max_request_size) {
                // Request too large
                Response res;
                res.status(413).text("Request Entity Too Large");
                auto serialized = res.serialize();
                ::send(client_sock, serialized.data(),
                       static_cast<int>(serialized.size()), 0);
                ::closesocket(client_sock);
                return;
            }

            auto term_pos = buffer.find(header_terminator);
            if (term_pos != std::string::npos) {
                headers_complete = true;
                break;
            }

            char tmp[4096];
            int received = ::recv(client_sock, tmp, static_cast<int>(sizeof(tmp)), 0);
            if (received <= 0) {
                // Connection closed or timed out
                ::closesocket(client_sock);
                return;
            }
            buffer.append(tmp, static_cast<size_t>(received));
        }

        if (!headers_complete) {
            ::closesocket(client_sock);
            return;
        }

        // ── Check Content-Length and read body if needed ──────────────────────
        auto cl_start = buffer.find("Content-Length:");
        if (cl_start == std::string::npos)
            cl_start = buffer.find("content-length:");
        if (cl_start == std::string::npos)
            cl_start = buffer.find("CONTENT-LENGTH:");

        if (cl_start != std::string::npos) {
            auto cl_val_start = cl_start + 15; // skip "Content-Length:"
            // Skip whitespace
            while (cl_val_start < buffer.size() &&
                   (buffer[cl_val_start] == ' ' || buffer[cl_val_start] == '\t'))
                ++cl_val_start;
            auto cl_val_end = buffer.find("\r\n", cl_val_start);
            if (cl_val_end != std::string::npos) {
                try {
                    size_t body_size = static_cast<size_t>(
                        std::stoull(buffer.substr(cl_val_start, cl_val_end - cl_val_start)));

                    auto header_end = buffer.find(header_terminator);
                    size_t body_offset = header_end + header_terminator.size();

                    // Read until we have enough body bytes
                    while (buffer.size() - body_offset < body_size) {
                        if (buffer.size() > cfg_.max_request_size) {
                            Response res;
                            res.status(413).text("Request Entity Too Large");
                            auto serialized = res.serialize();
                            ::send(client_sock, serialized.data(),
                                   static_cast<int>(serialized.size()), 0);
                            ::closesocket(client_sock);
                            return;
                        }
                        char tmp[4096];
                        int received = ::recv(client_sock, tmp,
                                              static_cast<int>(sizeof(tmp)), 0);
                        if (received <= 0) {
                            ::closesocket(client_sock);
                            return;
                        }
                        buffer.append(tmp, static_cast<size_t>(received));
                    }
                } catch (...) {
                    // Bad Content-Length — fall through and let parser handle it
                }
            }
        }

        // ── Parse the request ─────────────────────────────────────────────────
        std::optional<Request> maybe_req;
        try {
            maybe_req = parse_http_request(buffer);
        } catch (const std::exception& ex) {
            Response res;
            res.status(400).json(JsonValue::object({
                {"error", JsonValue(std::string(ex.what()))}
            }));
            if (cfg_.cors_enabled) {
                res.header("Access-Control-Allow-Origin",  cfg_.cors_origin);
                res.header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, PATCH, OPTIONS");
                res.header("Access-Control-Allow-Headers", "Content-Type, Authorization");
            }
            auto serialized = res.serialize();
            ::send(client_sock, serialized.data(),
                   static_cast<int>(serialized.size()), 0);
            ::closesocket(client_sock);
            return;
        }

        if (!maybe_req.has_value()) {
            // Incomplete request — send 400
            Response res;
            res.status(400).text("Bad Request");
            auto serialized = res.serialize();
            ::send(client_sock, serialized.data(),
                   static_cast<int>(serialized.size()), 0);
            ::closesocket(client_sock);
            return;
        }

        Request& req = *maybe_req;

        // ── Build response ────────────────────────────────────────────────────
        Response res;

        bool dispatched = false;
        try {
            dispatched = router_.dispatch(req, res);
        } catch (const std::exception& ex) {
            res = Response{};
            res.status(500).json(JsonValue::object({
                {"error", JsonValue(std::string(ex.what()))}
            }));
            dispatched = true;
        } catch (...) {
            res = Response{};
            res.status(500).json(JsonValue::object({
                {"error", JsonValue("Internal server error")}
            }));
            dispatched = true;
        }

        if (!dispatched) {
            // No route matched
            if (res.get_status() == 405) {
                res.json(JsonValue::object({{"error", JsonValue("Method Not Allowed")}}));
            } else {
                res.status(404).json(JsonValue::object({{"error", JsonValue("Not Found")}}));
            }
        }

        // ── CORS headers ──────────────────────────────────────────────────────
        if (cfg_.cors_enabled) {
            res.header("Access-Control-Allow-Origin",  cfg_.cors_origin);
            res.header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, PATCH, OPTIONS");
            res.header("Access-Control-Allow-Headers", "Content-Type, Authorization");
        }

        // ── Send response ─────────────────────────────────────────────────────
        auto serialized = res.serialize();
        const char* send_ptr = serialized.data();
        int remaining = static_cast<int>(serialized.size());

        while (remaining > 0) {
            int sent = ::send(client_sock, send_ptr, remaining, 0);
            if (sent <= 0) {
                ::closesocket(client_sock);
                return;
            }
            send_ptr  += sent;
            remaining -= sent;
        }

        // ── Keep-alive check ──────────────────────────────────────────────────
        std::string conn_hdr = req.header("connection");
        // HTTP/1.1 defaults to keep-alive
        bool is_http11 = (req.version == "HTTP/1.1");
        if (is_http11 && conn_hdr != "close") {
            keep_alive = true;
        } else if (conn_hdr == "keep-alive") {
            keep_alive = true;
        } else {
            keep_alive = false;
        }

        if (keep_alive) {
            // Consume the processed request bytes from the buffer
            auto header_end = buffer.find(header_terminator);
            size_t body_offset = header_end + header_terminator.size();
            size_t body_size = req.body.size();
            size_t consumed = body_offset + body_size;
            if (consumed <= buffer.size())
                buffer.erase(0, consumed);
            else
                buffer.clear();
        }
    }

    ::closesocket(client_sock);
}

} // namespace rtf
