# RTF — Real-Time Framework Documentation

A C++20 backend framework for game servers, real-time apps, and any TCP-based
service that needs rooms, message routing, and a thread pool. No third-party
dependencies — WinSock2 + C++ standard library only.

---

## Table of Contents

1. [Architecture Overview](#1-architecture-overview)
2. [Getting Started](#2-getting-started)
3. [API Reference](#3-api-reference)
   - [ServerConfig](#serverconfig)
   - [Server](#server)
   - [Connection](#connection)
   - [Message](#message)
   - [Serializer / Deserializer](#serializer--deserializer)
   - [Router](#router)
   - [Room / RoomManager](#room--roommanager)
   - [ThreadPool](#threadpool)
4. [Wire Protocol](#4-wire-protocol)
5. [Message Type Convention](#5-message-type-convention)
6. [Building a Production Backend](#6-building-a-production-backend)
   - [Project layout](#61-project-layout)
   - [Configuration](#62-configuration)
   - [Logging](#63-logging)
   - [Authentication](#64-authentication)
   - [Graceful shutdown](#65-graceful-shutdown)
   - [Connection limits and rate limiting](#66-connection-limits-and-rate-limiting)
   - [Error handling strategy](#67-error-handling-strategy)
   - [Scaling the thread pool](#68-scaling-the-thread-pool)
   - [TLS / encryption](#69-tls--encryption)
   - [Health check endpoint](#610-health-check-endpoint)
   - [Windows Service deployment](#611-windows-service-deployment)
7. [Complete Production Example — Game Lobby Server](#7-complete-production-example--game-lobby-server)
8. [Common Patterns](#8-common-patterns)
9. [Thread Safety Reference](#9-thread-safety-reference)
10. [Limitations and Known Constraints](#10-limitations-and-known-constraints)

---

## 1. Architecture Overview

```
┌──────────────────────────────────────────────────────┐
│                    Your Application                   │
│  ┌────────────┐  ┌────────┐  ┌────────────────────┐  │
│  │   Router   │  │  Room  │  │  Your game logic   │  │
│  │ (dispatch) │  │Manager │  │  (handlers)        │  │
│  └─────┬──────┘  └───┬────┘  └────────────────────┘  │
│        │             │                                │
│  ──────┼─────────────┼────────────────────────────   │
│        ↓             ↓                                │
│  ┌──────────────────────────────────────────────┐    │
│  │               Server                          │    │
│  │   WSAPoll loop  ·  accept()  ·  ThreadPool   │    │
│  └────────────────────┬─────────────────────────┘    │
│                       ↓                              │
│  ┌──────────────────────────────────────────────┐    │
│  │         Connection  (per client)              │    │
│  │   recv_buf  ·  send_buf  ·  Message framing  │    │
│  └──────────────────────────────────────────────┘    │
└──────────────────────────────────────────────────────┘
```

### Key design decisions

| Concern | How RTF handles it |
|---|---|
| I/O model | Single-threaded `WSAPoll` loop — no locks on hot path |
| Work dispatch | `ThreadPool` — handlers run on worker threads, never blocking I/O |
| Message framing | 6-byte binary header — no delimiters, no string scanning |
| Memory | Contiguous `std::vector<std::byte>` receive/send buffers |
| Ownership | `std::shared_ptr<Connection>` passed to handlers, safe to hold |
| Rooms | `std::weak_ptr` membership — dead clients are swept lazily |

### Thread model

```
Main thread ──► server.start()
                   │
                   ▼
          [ I/O thread = calling thread ]
          WSAPoll  →  accept / recv / flush
                   │
                   ▼
          [ ThreadPool workers ]
          on_connect / on_disconnect / on_message callbacks
```

`on_connect`, `on_disconnect`, and `on_message` always run on pool threads.
The I/O thread only reads/writes bytes; it never calls your code directly.

---

## 2. Getting Started

### Prerequisites

- Windows 10/11
- Visual Studio 2022 (MSVC) or MinGW with C++20 support
- CMake 3.20+

### Build

```powershell
# Configure
& "C:\Program Files\CMake\bin\cmake.exe" `
    -S C:\path\to\Build `
    -B C:\path\to\Build\build `
    -G "Visual Studio 17 2022" -A x64

# Build
& "C:\Program Files\CMake\bin\cmake.exe" `
    --build C:\path\to\Build\build --config Release
```

### Add RTF to your own CMake project

```cmake
add_subdirectory(path/to/Build)          # or use FetchContent

add_executable(my_server main.cpp)
target_link_libraries(my_server PRIVATE rtf)
```

### Minimal server (30 lines)

```cpp
#include <rtf/rtf.hpp>
#include <iostream>

int main() {
    rtf::Socket::wsa_init();              // required once at startup

    rtf::Server server({ .port = 9000 });

    server.on_connect([](auto conn) {
        std::cout << "connect  id=" << conn->id() << "\n";
    });

    server.on_disconnect([](rtf::ConnectionId id) {
        std::cout << "disconnect id=" << id << "\n";
    });

    server.on_message([](auto conn, rtf::Message msg) {
        conn->send(msg);                  // echo back
    });

    server.start();                       // blocks
}
```

---

## 3. API Reference

### ServerConfig

```cpp
struct ServerConfig {
    uint16_t port             = 8080;
    size_t   backlog          = 128;   // listen() backlog queue depth
    size_t   thread_pool_size =        // defaults to hardware_concurrency()
        std::thread::hardware_concurrency();
};
```

### Server

```cpp
class Server : NonCopyable {
public:
    explicit Server(ServerConfig cfg = {});

    // Register callbacks before calling start().
    void on_connect   (std::function<void(std::shared_ptr<Connection>)>);
    void on_disconnect(std::function<void(ConnectionId)>);
    void on_message   (std::function<void(std::shared_ptr<Connection>, Message)>);

    void start();   // Blocks the calling thread. Call stop() from another thread.
    void stop();    // Thread-safe. Signals the I/O loop to exit.
};
```

**Lifecycle:**
```
Server server(cfg);
server.on_connect(...);
server.on_message(...);
server.on_disconnect(...);
server.start();          // ← returns only after stop() is called
```

**Typical pattern — run server on a background thread:**
```cpp
std::jthread srv_thread([&server]{ server.start(); });
// ... later:
server.stop();
```

### Connection

```cpp
class Connection : NonCopyable {
public:
    ConnectionId id()    const noexcept;   // unique, monotonically increasing
    bool         alive() const noexcept;   // false after close/error

    void close()  noexcept;                // close and mark dead
    void send(const Message& msg);         // thread-safe, buffers the message
    // receive() and flush() are called internally by Server — do not call them.
};
```

`send()` is fully thread-safe. You can hold a `shared_ptr<Connection>` and call
`send()` from any thread, including your own game-logic threads.

### Message

```cpp
struct Message {
    uint16_t               type{0};
    std::vector<std::byte> payload;

    std::vector<std::byte>        serialize()   const;
    static std::optional<Message> deserialize(std::span<const std::byte>, size_t& consumed);
};
```

Construct a message:
```cpp
rtf::Message msg;
msg.type    = MY_MSG_TYPE;
msg.payload = rtf::Serializer{}.write_string("hello").take();
```

### Serializer / Deserializer

All values are written/read in **little-endian** byte order.

**Serializer** — builds a binary payload:
```cpp
rtf::Serializer s;
s.write_u8(42)
 .write_u16(1000)
 .write_u32(999999)
 .write_string("player_name");   // 2-byte len + bytes

std::vector<std::byte> payload = s.take();  // moves the buffer out
```

**Deserializer** — reads a binary payload:
```cpp
rtf::Deserializer d(msg.payload);
uint8_t  flags  = d.read_u8();
uint16_t seq    = d.read_u16();
uint32_t score  = d.read_u32();
std::string name = d.read_string();

if (!d.ok()) {
    // payload was shorter than expected — discard
    return;
}
```

`ok()` returns `false` if any read went past the end of the buffer.
Always check `ok()` before acting on deserialized values.

### Router

```cpp
class Router {
public:
    using Handler = std::function<void(std::shared_ptr<Connection>, Message)>;

    void on(uint16_t type, Handler h);                            // register
    void dispatch(std::shared_ptr<Connection>, Message) const;    // call handler
};
```

Wire the router into the server once:
```cpp
server.on_message([&router](auto conn, auto msg) {
    router.dispatch(std::move(conn), std::move(msg));
});
```

Then register handlers individually:
```cpp
router.on(MSG_LOGIN,   handle_login);
router.on(MSG_MOVE,    handle_move);
router.on(MSG_CHAT,    handle_chat);
```

### Room / RoomManager

```cpp
class Room {
public:
    RoomId             id()   const noexcept;
    const std::string& name() const noexcept;
    size_t             size() const;

    void join     (std::shared_ptr<Connection> conn);
    void leave    (ConnectionId cid);
    void broadcast(const Message& msg);    // thread-safe
};

class RoomManager {
public:
    std::shared_ptr<Room> create(std::string name);
    std::shared_ptr<Room> get(RoomId id) const;   // nullptr if not found
    void destroy   (RoomId id);
    void leave_all (ConnectionId cid);            // call on disconnect
};
```

`broadcast()` skips connections whose `shared_ptr` has expired (already
disconnected) and removes them from the member list automatically.

### ThreadPool

```cpp
class ThreadPool {
public:
    explicit ThreadPool(size_t threads = hardware_concurrency());

    template<typename F>
    void enqueue(F&& task);   // post any callable

    void stop();              // drain and join; called automatically by destructor
};
```

The pool is mainly used internally by `Server` but is also useful for
offloading heavy game-logic work:

```cpp
pool.enqueue([player_id, snapshot] {
    compute_physics_update(player_id, snapshot);
});
```

---

## 4. Wire Protocol

```
 0       1       2       3       4       5       6 ...
 ┌───────────────────────┬───────────────┬─────────────────────┐
 │  total_len  (4 bytes) │ type (2 bytes)│  payload  (N bytes) │
 │  little-endian uint32 │  LE uint16    │  application data   │
 └───────────────────────┴───────────────┴─────────────────────┘
```

- `total_len` = 6 (header) + `payload.size()`
- `type` is your application-defined message type ID
- Maximum payload size: `2^32 - 7` bytes (limited by `total_len`)
- Framing is handled by RTF automatically — you only work with `Message`

---

## 5. Message Type Convention

Define message types as `uint16_t` constants in a shared header:

```cpp
// msg_types.hpp — shared between server and client

namespace Msg {
    // System (0x0001–0x00FF)
    constexpr uint16_t PING         = 0x0001;
    constexpr uint16_t PONG         = 0x0002;
    constexpr uint16_t ERROR        = 0x0003;

    // Auth (0x0100–0x01FF)
    constexpr uint16_t LOGIN_REQ    = 0x0100;
    constexpr uint16_t LOGIN_OK     = 0x0101;
    constexpr uint16_t LOGIN_FAIL   = 0x0102;

    // Lobby (0x0200–0x02FF)
    constexpr uint16_t ROOM_LIST    = 0x0200;
    constexpr uint16_t ROOM_JOIN    = 0x0201;
    constexpr uint16_t ROOM_LEAVE   = 0x0202;
    constexpr uint16_t ROOM_CHAT    = 0x0203;

    // Game (0x0300–0x03FF)
    constexpr uint16_t PLAYER_MOVE  = 0x0300;
    constexpr uint16_t GAME_STATE   = 0x0301;
    constexpr uint16_t GAME_OVER    = 0x0302;
}
```

---

## 6. Building a Production Backend

### 6.1 Project layout

```
my_game_server/
├── CMakeLists.txt
├── config/
│   └── server.ini              ← loaded at startup
├── include/
│   └── msg_types.hpp
│   └── player_session.hpp
│   └── game_state.hpp
├── src/
│   ├── main.cpp                ← wires everything together, runs server
│   ├── config.hpp/.cpp         ← ini/env-var config reader
│   ├── logger.hpp/.cpp         ← thread-safe logger
│   ├── auth.hpp/.cpp           ← token validation
│   ├── handlers/
│   │   ├── auth_handler.cpp    ← MSG_LOGIN_REQ handler
│   │   ├── lobby_handler.cpp   ← MSG_ROOM_JOIN, MSG_ROOM_CHAT
│   │   └── game_handler.cpp    ← MSG_PLAYER_MOVE, etc.
│   └── services/
│       ├── session_store.hpp   ← ConnectionId → PlayerSession map
│       └── match_maker.hpp     ← pairs players into rooms
└── third_party/
    └── Build/                  ← RTF as a subdirectory
```

### 6.2 Configuration

Read from environment variables at startup (simplest, works in Docker / Windows Service):

```cpp
// config.hpp
struct Config {
    uint16_t    port             = 9000;
    size_t      thread_count     = std::thread::hardware_concurrency();
    size_t      max_connections  = 10000;
    std::string log_level        = "info";
    std::string auth_secret      = "";

    static Config from_env() {
        Config c;
        if (auto* p = std::getenv("PORT"))
            c.port = static_cast<uint16_t>(std::stoi(p));
        if (auto* p = std::getenv("THREADS"))
            c.thread_count = std::stoul(p);
        if (auto* p = std::getenv("MAX_CONNS"))
            c.max_connections = std::stoul(p);
        if (auto* p = std::getenv("AUTH_SECRET"))
            c.auth_secret = p;
        return c;
    }
};
```

### 6.3 Logging

A minimal thread-safe logger using `std::mutex` (zero dependencies):

```cpp
// logger.hpp
#pragma once
#include <chrono>
#include <iostream>
#include <mutex>
#include <string_view>

enum class LogLevel { DEBUG, INFO, WARN, ERROR };

class Logger {
public:
    static Logger& get() { static Logger inst; return inst; }

    void set_level(LogLevel l) { min_level_ = l; }

    template<typename... Args>
    void info (std::string_view fmt, Args&&... args) { log(LogLevel::INFO,  fmt, args...); }
    void warn (std::string_view msg)                 { log(LogLevel::WARN,  msg); }
    void error(std::string_view msg)                 { log(LogLevel::ERROR, msg); }

private:
    std::mutex  mx_;
    LogLevel    min_level_ = LogLevel::INFO;

    void log(LogLevel l, std::string_view msg) {
        if (l < min_level_) return;
        auto now = std::chrono::system_clock::now();
        auto t   = std::chrono::system_clock::to_time_t(now);
        char buf[32]; std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        std::lock_guard lk(mx_);
        std::cout << buf << " [" << level_str(l) << "] " << msg << "\n";
    }

    static const char* level_str(LogLevel l) {
        switch (l) {
            case LogLevel::DEBUG: return "DEBUG";
            case LogLevel::INFO:  return "INFO ";
            case LogLevel::WARN:  return "WARN ";
            case LogLevel::ERROR: return "ERROR";
        }
        return "?";
    }
};

#define LOG_INFO(msg)  Logger::get().info(msg)
#define LOG_WARN(msg)  Logger::get().warn(msg)
#define LOG_ERROR(msg) Logger::get().error(msg)
```

### 6.4 Authentication

Every client must send a `MSG_LOGIN_REQ` as their **first message**. Keep
an unauthenticated set and gate all other handlers:

```cpp
// session_store.hpp
struct PlayerSession {
    ConnectionId conn_id;
    std::string  player_id;
    std::string  display_name;
    bool         authenticated = false;
    RoomId       current_room  = 0;
};

class SessionStore {
public:
    void   add   (ConnectionId id)                      { std::lock_guard lk(mx_); sessions_[id] = {id}; }
    void   remove(ConnectionId id)                      { std::lock_guard lk(mx_); sessions_.erase(id); }
    PlayerSession* get(ConnectionId id) {
        std::lock_guard lk(mx_);
        auto it = sessions_.find(id);
        return (it != sessions_.end()) ? &it->second : nullptr;
    }
private:
    std::mutex mx_;
    std::unordered_map<ConnectionId, PlayerSession> sessions_;
};
```

```cpp
// auth_handler.cpp
void handle_login(std::shared_ptr<rtf::Connection> conn,
                  rtf::Message msg,
                  SessionStore& sessions,
                  const std::string& secret)
{
    rtf::Deserializer d(msg.payload);
    std::string token = d.read_string();
    if (!d.ok()) { conn->close(); return; }

    // Validate token (JWT, HMAC, database lookup — your choice)
    auto* session = sessions.get(conn->id());
    if (!session) { conn->close(); return; }

    if (token == secret /* replace with real validation */) {
        session->authenticated = true;
        session->player_id     = "player_" + std::to_string(conn->id());

        rtf::Message reply;
        reply.type    = Msg::LOGIN_OK;
        reply.payload = rtf::Serializer{}.write_string(session->player_id).take();
        conn->send(reply);
    } else {
        rtf::Message reply;
        reply.type    = Msg::LOGIN_FAIL;
        reply.payload = rtf::Serializer{}.write_string("invalid token").take();
        conn->send(reply);
        conn->close();
    }
}

// Gate every non-auth handler:
router.on(Msg::PLAYER_MOVE, [&](auto conn, auto msg) {
    auto* session = sessions.get(conn->id());
    if (!session || !session->authenticated) {
        conn->close();
        return;
    }
    handle_player_move(conn, msg, *session, rooms);
});
```

### 6.5 Graceful shutdown

Handle `Ctrl+C` and Windows shutdown signals cleanly:

```cpp
// main.cpp
#include <windows.h>

static rtf::Server* g_server = nullptr;

BOOL WINAPI ctrl_handler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_SHUTDOWN_EVENT) {
        LOG_INFO("Shutdown signal received — stopping server");
        if (g_server) g_server->stop();
        return TRUE;
    }
    return FALSE;
}

int main() {
    rtf::Socket::wsa_init();
    auto cfg    = Config::from_env();
    rtf::Server server({ .port = cfg.port, .thread_pool_size = cfg.thread_count });
    g_server = &server;

    SetConsoleCtrlHandler(ctrl_handler, TRUE);

    // ... register handlers ...

    LOG_INFO("Server starting on port " + std::to_string(cfg.port));
    server.start();
    LOG_INFO("Server stopped cleanly");
    rtf::Socket::wsa_cleanup();
}
```

### 6.6 Connection limits and rate limiting

Enforce limits inside `on_connect`:

```cpp
std::atomic<size_t> active_connections{0};

server.on_connect([&](std::shared_ptr<rtf::Connection> conn) {
    if (active_connections.load() >= cfg.max_connections) {
        LOG_WARN("Connection limit reached — rejecting client");
        conn->close();
        return;
    }
    active_connections.fetch_add(1);
    sessions.add(conn->id());
    LOG_INFO("Client " + std::to_string(conn->id()) + " connected ("
             + std::to_string(active_connections.load()) + " active)");
});

server.on_disconnect([&](rtf::ConnectionId id) {
    active_connections.fetch_sub(1);
    rooms.leave_all(id);
    sessions.remove(id);
});
```

**Per-connection rate limiting** (token bucket, no dependencies):

```cpp
struct RateLimiter {
    std::chrono::steady_clock::time_point last_refill = std::chrono::steady_clock::now();
    int tokens = 100;          // max burst
    const int rate_per_sec = 50;

    bool allow() {
        auto now    = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration<double>(now - last_refill).count();
        tokens = std::min(100, tokens + static_cast<int>(elapsed * rate_per_sec));
        last_refill = now;
        if (tokens > 0) { --tokens; return true; }
        return false;
    }
};

// Store per-connection in SessionStore, check in every handler.
```

### 6.7 Error handling strategy

```
Connection error (recv/send fails)
  └─ Connection::alive() → false
       └─ Server removes it in the sweep → on_disconnect fires

Handler exception
  └─ Wrap on_message in try/catch:

server.on_message([&](auto conn, auto msg) {
    try {
        router.dispatch(std::move(conn), std::move(msg));
    } catch (const std::exception& e) {
        LOG_ERROR("Handler threw: " + std::string(e.what()));
        conn->close();
    }
});

Malformed message (short payload)
  └─ Always check Deserializer::ok() after reading
  └─ If !ok(): close the connection
```

### 6.8 Scaling the thread pool

| Workload | Recommended thread_pool_size |
|---|---|
| CPU-bound (physics, AI) | `hardware_concurrency()` |
| I/O-bound (DB calls, file reads) | `hardware_concurrency() * 2` |
| Mixed | `hardware_concurrency() + 4` |
| Single-machine, low latency | 4–8 threads |

The WSAPoll I/O loop is single-threaded and scales to thousands of
connections without extra threads (epoll-equivalent on Windows). Only
your handler callbacks use the thread pool.

### 6.9 TLS / encryption

RTF itself does not implement TLS. For encrypted connections use one of:

**Option A — TLS termination proxy (recommended for production)**

Put Nginx or stunnel in front of your RTF server. Clients connect to the
proxy over TLS; the proxy forwards plain TCP to `127.0.0.1:PORT`.

```
Client ─(TLS)─► Nginx/stunnel :443 ─(plain TCP)─► RTF Server :9000
```

**Option B — SChannel (Windows built-in TLS, no extra deps)**

Wrap `Connection`'s send/receive with Windows SChannel APIs. This is complex
to implement but keeps zero third-party dependencies. Recommended only if a
proxy is not possible.

**Option C — Add OpenSSL or mbedTLS**

Wrap your CMake build to include one of these libraries, then wrap the socket
I/O in SSL_read/SSL_write.

### 6.10 Health check endpoint

Run a separate minimal HTTP endpoint on a different port so load balancers
and monitoring tools can probe liveness:

```cpp
// health_check.cpp — runs in its own thread
#include <winsock2.h>
#include <string>
#include <thread>

void run_health_check(uint16_t http_port, std::atomic<bool>& running) {
    SOCKET srv = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    int opt = 1;
    ::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(http_port);
    addr.sin_addr.s_addr = INADDR_ANY;
    ::bind(srv, (sockaddr*)&addr, sizeof(addr));
    ::listen(srv, 5);

    while (running.load()) {
        SOCKET client = ::accept(srv, nullptr, nullptr);
        if (client == INVALID_SOCKET) break;

        const std::string response =
            "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK";
        ::send(client, response.data(), (int)response.size(), 0);
        ::closesocket(client);
    }
    ::closesocket(srv);
}

// In main:
std::jthread hc([&]{ run_health_check(8081, running_flag); });
```

### 6.11 Windows Service deployment

To run as a Windows Service (auto-start, survives reboots):

```powershell
# Build release executable
& "C:\Program Files\CMake\bin\cmake.exe" --build build --config Release

# Install as service
sc.exe create "MyGameServer" `
    binPath= "C:\path\to\build\Release\my_game_server.exe" `
    start= auto `
    DisplayName= "My Game Server"

# Start / stop
sc.exe start MyGameServer
sc.exe stop  MyGameServer
```

For a proper Windows Service with `ServiceMain` / `SetServiceStatus`:
wrap `main()` using the Windows Service Control Manager API. The
`ctrl_handler` pattern from §6.5 maps cleanly to `SERVICE_CONTROL_STOP`.

---

## 7. Complete Production Example — Game Lobby Server

This wires together all the patterns above into a realistic lobby:

```cpp
// main.cpp
#include <rtf/rtf.hpp>
#include <windows.h>
#include <atomic>
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_map>

// ── Message types ─────────────────────────────────────────────────────────────
namespace Msg {
    constexpr uint16_t PING        = 0x0001;
    constexpr uint16_t PONG        = 0x0002;
    constexpr uint16_t LOGIN_REQ   = 0x0100;
    constexpr uint16_t LOGIN_OK    = 0x0101;
    constexpr uint16_t LOGIN_FAIL  = 0x0102;
    constexpr uint16_t ROOM_LIST   = 0x0200;
    constexpr uint16_t ROOM_JOIN   = 0x0201;
    constexpr uint16_t ROOM_LEAVE  = 0x0202;
    constexpr uint16_t ROOM_CHAT   = 0x0203;
    constexpr uint16_t PLAYER_MOVE = 0x0300;
}

// ── Session store ─────────────────────────────────────────────────────────────
struct Session {
    rtf::ConnectionId conn_id;
    std::string       player_name;
    bool              authed = false;
    rtf::RoomId       room   = 0;
};

class SessionStore {
public:
    void add(rtf::ConnectionId id)    { std::lock_guard lk(mx_); sessions_[id] = {id}; }
    void remove(rtf::ConnectionId id) { std::lock_guard lk(mx_); sessions_.erase(id); }
    Session* get(rtf::ConnectionId id) {
        std::lock_guard lk(mx_);
        auto it = sessions_.find(id);
        return it != sessions_.end() ? &it->second : nullptr;
    }
private:
    std::mutex mx_;
    std::unordered_map<rtf::ConnectionId, Session> sessions_;
};

// ── Helpers ───────────────────────────────────────────────────────────────────
rtf::Message make_msg(uint16_t type, std::string_view text = {}) {
    rtf::Message m;
    m.type = type;
    if (!text.empty())
        m.payload = rtf::Serializer{}.write_string(std::string(text)).take();
    return m;
}

// ── Global state ──────────────────────────────────────────────────────────────
static rtf::Server*   g_server = nullptr;

BOOL WINAPI on_ctrl(DWORD t) {
    if (t == CTRL_C_EVENT || t == CTRL_CLOSE_EVENT) {
        if (g_server) g_server->stop();
        return TRUE;
    }
    return FALSE;
}

// ── Entry point ───────────────────────────────────────────────────────────────
int main() {
    rtf::Socket::wsa_init();
    SetConsoleCtrlHandler(on_ctrl, TRUE);

    rtf::ServerConfig cfg;
    cfg.port = 9000;

    rtf::Server      server(cfg);
    rtf::RoomManager rooms;
    rtf::Router      router;
    SessionStore     sessions;

    auto lobby  = rooms.create("lobby");
    auto arena1 = rooms.create("arena-1");

    g_server = &server;

    // ── on_connect ─────────────────────────────────────────────────────────
    server.on_connect([&](std::shared_ptr<rtf::Connection> conn) {
        sessions.add(conn->id());
        std::cout << "connect  id=" << conn->id() << "\n";
    });

    // ── on_disconnect ──────────────────────────────────────────────────────
    server.on_disconnect([&](rtf::ConnectionId id) {
        rooms.leave_all(id);
        sessions.remove(id);
        std::cout << "disconn  id=" << id << "\n";
    });

    // ── Ping / Pong ────────────────────────────────────────────────────────
    router.on(Msg::PING, [](auto conn, auto /*msg*/) {
        conn->send(make_msg(Msg::PONG));
    });

    // ── Login ──────────────────────────────────────────────────────────────
    router.on(Msg::LOGIN_REQ, [&](auto conn, auto msg) {
        rtf::Deserializer d(msg.payload);
        std::string name = d.read_string();
        if (!d.ok() || name.empty() || name.size() > 32) {
            conn->send(make_msg(Msg::LOGIN_FAIL, "invalid name"));
            conn->close();
            return;
        }
        auto* s = sessions.get(conn->id());
        if (!s) { conn->close(); return; }

        s->authed      = true;
        s->player_name = name;

        lobby->join(conn);
        s->room = lobby->id();

        conn->send(make_msg(Msg::LOGIN_OK, name));
        lobby->broadcast(make_msg(Msg::ROOM_CHAT,
            name + " joined the lobby"));
    });

    // ── Room list ──────────────────────────────────────────────────────────
    router.on(Msg::ROOM_LIST, [&](auto conn, auto /*msg*/) {
        auto* s = sessions.get(conn->id());
        if (!s || !s->authed) { conn->close(); return; }

        // Serialize: [u32 count] then for each room: [u32 id][string name]
        rtf::Serializer ser;
        ser.write_u32(2);
        ser.write_u32(lobby->id());    ser.write_string(lobby->name());
        ser.write_u32(arena1->id());   ser.write_string(arena1->name());

        rtf::Message reply;
        reply.type    = Msg::ROOM_LIST;
        reply.payload = ser.take();
        conn->send(reply);
    });

    // ── Join room ──────────────────────────────────────────────────────────
    router.on(Msg::ROOM_JOIN, [&](auto conn, auto msg) {
        auto* s = sessions.get(conn->id());
        if (!s || !s->authed) { conn->close(); return; }

        rtf::Deserializer d(msg.payload);
        rtf::RoomId target_id = d.read_u32();
        if (!d.ok()) return;

        auto target = rooms.get(target_id);
        if (!target) {
            conn->send(make_msg(Msg::ROOM_LEAVE, "room not found"));
            return;
        }

        // Leave current room
        auto old = rooms.get(s->room);
        if (old) {
            old->leave(conn->id());
            old->broadcast(make_msg(Msg::ROOM_CHAT,
                s->player_name + " left " + old->name()));
        }

        // Join new room
        target->join(conn);
        s->room = target_id;
        target->broadcast(make_msg(Msg::ROOM_CHAT,
            s->player_name + " joined " + target->name()));
    });

    // ── Chat ───────────────────────────────────────────────────────────────
    router.on(Msg::ROOM_CHAT, [&](auto conn, auto msg) {
        auto* s = sessions.get(conn->id());
        if (!s || !s->authed) { conn->close(); return; }

        rtf::Deserializer d(msg.payload);
        std::string text = d.read_string();
        if (!d.ok() || text.empty() || text.size() > 512) return;

        auto room = rooms.get(s->room);
        if (!room) return;

        room->broadcast(make_msg(Msg::ROOM_CHAT,
            "[" + s->player_name + "] " + text));
    });

    // ── Player move ────────────────────────────────────────────────────────
    router.on(Msg::PLAYER_MOVE, [&](auto conn, auto msg) {
        auto* s = sessions.get(conn->id());
        if (!s || !s->authed) { conn->close(); return; }

        // Forward the raw position update to every room member except sender.
        auto room = rooms.get(s->room);
        if (room) room->broadcast(msg);
    });

    // ── Wire router ────────────────────────────────────────────────────────
    server.on_message([&](auto conn, auto msg) {
        try {
            router.dispatch(std::move(conn), std::move(msg));
        } catch (const std::exception& e) {
            std::cerr << "handler error: " << e.what() << "\n";
        }
    });

    std::cout << "Game lobby server on port " << cfg.port << "\n";
    server.start();
    std::cout << "Server stopped.\n";

    rtf::Socket::wsa_cleanup();
}
```

---

## 8. Common Patterns

### Broadcast to a subset of connections

```cpp
// Broadcast to a set of ConnectionIds (e.g. a match, not a room)
void broadcast_to(const std::vector<std::shared_ptr<rtf::Connection>>& conns,
                  const rtf::Message& msg) {
    for (auto& c : conns)
        if (c && c->alive())
            c->send(msg);
}
```

### Timed events (e.g. game tick at 60 Hz)

```cpp
// Run in a std::jthread alongside the server
std::jthread tick_thread([&server_running, &game_state, &rooms](std::stop_token st) {
    using namespace std::chrono;
    auto next = steady_clock::now();
    while (!st.stop_requested()) {
        next += milliseconds(16);     // ~60 Hz
        std::this_thread::sleep_until(next);

        auto state_msg = game_state.serialize_snapshot();
        rooms.get(arena_id)->broadcast(state_msg);
    }
});
```

### Request-response correlation

Give each request a sequence number; echo it back in the response:

```cpp
// Client sends: [u32 seq][... payload ...]
// Server reads seq, includes it in every reply
rtf::Deserializer d(msg.payload);
uint32_t seq = d.read_u32();
// ...
rtf::Message reply;
reply.type = Msg::SOME_RESPONSE;
reply.payload = rtf::Serializer{}.write_u32(seq).write_string(result).take();
conn->send(reply);
```

### Periodic cleanup of empty rooms

```cpp
std::jthread cleanup_thread([&rooms, &arena_ids](std::stop_token st) {
    while (!st.stop_requested()) {
        std::this_thread::sleep_for(std::chrono::seconds(30));
        for (auto id : arena_ids) {
            auto room = rooms.get(id);
            if (room && room->size() == 0) {
                rooms.destroy(id);
                arena_ids.erase(id);
            }
        }
    }
});
```

---

## 9. Thread Safety Reference

| Method | Thread-safe? | Notes |
|---|---|---|
| `Connection::send()` | Yes | Locks send_mutex_ |
| `Connection::alive()` | Yes | Atomic read |
| `Connection::close()` | Yes | Atomic write |
| `Room::broadcast()` | Yes | Locks member map |
| `Room::join()` | Yes | Locks member map |
| `Room::leave()` | Yes | Locks member map |
| `RoomManager::create()` | Yes | Locks room map |
| `RoomManager::get()` | Yes | Locks room map |
| `RoomManager::leave_all()` | Yes | Locks room map |
| `Router::dispatch()` | Yes | Read-only after setup |
| `Router::on()` | **No** | Register before `server.start()` |
| `ThreadPool::enqueue()` | Yes | Locks task queue |
| `Server::stop()` | Yes | Atomic write |
| `Server::on_connect/message/disconnect()` | **No** | Set before `start()` |
| `SessionStore::get/add/remove()` | Yes | Locks sessions map |

---

## 10. Limitations and Known Constraints

| Limitation | Impact | Workaround |
|---|---|---|
| Windows-only (WinSock2) | Cannot run on Linux/macOS as-is | Abstract socket layer; replace with POSIX sockets for cross-platform |
| No built-in TLS | Traffic is unencrypted | Use Nginx TLS termination or SChannel wrapper (§6.9) |
| No built-in WebSocket | Browser clients cannot connect natively | Implement HTTP Upgrade handshake + WebSocket framing layer |
| Single I/O thread | CPU-bound I/O operations block all clients | Keep handlers non-blocking; push work to ThreadPool |
| Max payload ~4 GB | Impractical at that size anyway | Split large transfers into chunks |
| `Router::on()` not thread-safe | Handlers must be registered before `start()` | Never modify router after `start()` |
| No reconnection state | Clients lose state on disconnect | Build session tokens in your auth layer (§6.4) |
