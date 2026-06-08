# RTF Framework CLI

param(
    [Parameter(Position=0)] [string]$Command = "help",
    [Parameter(Position=1)] [string]$Name    = "",
    [switch]$rest,
    [switch]$rt,
    [switch]$dbg,
    [switch]$release,
    [switch]$version,
    [switch]$help
)

$RTF_HOME    = "C:\rtf"
$CMAKE       = "C:\Program Files\CMake\bin\cmake.exe"
$RTF_VERSION = "1.0.0"

# ── Color helpers ─────────────────────────────────────────────────────────────
function Write-Ok   { param($msg) Write-Host $msg -ForegroundColor Green  }
function Write-Info { param($msg) Write-Host $msg -ForegroundColor Cyan   }
function Write-Warn { param($msg) Write-Host $msg -ForegroundColor Yellow }
function Write-Err  { param($msg) Write-Host $msg -ForegroundColor Red    }
function Write-Bold { param($msg) Write-Host $msg -ForegroundColor White  }

# ── cmake resolution ──────────────────────────────────────────────────────────
function Resolve-Cmake {
    if (-not (Test-Path $CMAKE)) {
        $found = (Get-Command cmake -ErrorAction SilentlyContinue)
        if ($found) { $script:CMAKE = $found.Source }
    }
    if (-not $CMAKE -or -not (Test-Path $CMAKE)) {
        Write-Err "cmake not found."
        Write-Err "Install CMake from https://cmake.org/download/ and ensure it is on your PATH."
        exit 1
    }
}

# ── Extract project name from CMakeLists.txt ──────────────────────────────────
function Get-ProjectName {
    $lines = Get-Content "CMakeLists.txt" -ErrorAction SilentlyContinue
    foreach ($line in $lines) {
        if ($line -match 'project\(\s*(\S+)') {
            return $Matches[1]
        }
    }
    return $null
}

# ── Build logic (shared between build and run) ────────────────────────────────
function Invoke-Build {
    param([string]$Config = "Release")

    Resolve-Cmake

    if (-not (Test-Path "CMakeLists.txt")) {
        Write-Err "Not an RTF project (no CMakeLists.txt found in current directory)."
        exit 1
    }

    $projName = Get-ProjectName
    if (-not $projName) {
        Write-Err "Could not determine project name from CMakeLists.txt."
        exit 1
    }

    Write-Info ""
    Write-Info "  Building '$projName' [$Config]..."
    Write-Info ""

    if (-not (Test-Path "build")) {
        Write-Info "  Configuring..."
        & $CMAKE -S . -B build -G "Visual Studio 17 2022" -A x64
        if ($LASTEXITCODE -ne 0) {
            Write-Err "  cmake configure failed (exit $LASTEXITCODE)."
            exit 1
        }
    }

    Write-Info "  Compiling..."
    & $CMAKE --build build --config $Config
    if ($LASTEXITCODE -ne 0) {
        Write-Err "  cmake build failed (exit $LASTEXITCODE)."
        exit 1
    }

    $exe = "build\$Config\$projName.exe"
    if (Test-Path $exe) {
        Write-Ok "  Build succeeded -> $exe"
    } else {
        Write-Ok "  Build succeeded."
    }

    return $projName
}

# =============================================================================
# COMMAND: new
# =============================================================================
if ($Command -eq "new") {

    if ($Name -eq "") {
        Write-Err "Usage: rtf new <project-name>"
        Write-Err "       rtf new my-api --rest"
        Write-Err "       rtf new my-server --rt"
        exit 1
    }

    if (Test-Path $Name) {
        Write-Err "Directory '$Name' already exists."
        exit 1
    }

    # Determine template
    $template = "rest"
    if ($rt)   { $template = "realtime" }
    if ($rest)  { $template = "rest" }

    Write-Info ""
    Write-Info "  Creating RTF project '$Name' (template: $template)..."
    Write-Info ""

    # Create directory structure
    New-Item -ItemType Directory -Force "$Name\src" | Out-Null

    # ── CMakeLists.txt ────────────────────────────────────────────────────────
    $cmake_content = @"
cmake_minimum_required(VERSION 3.20)
project($Name LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Find RTF
list(APPEND CMAKE_PREFIX_PATH "C:/rtf/cmake")
find_package(rtf CONFIG REQUIRED)

add_executable($Name src/main.cpp)
target_link_libraries($Name PRIVATE rtf)

if(MSVC)
    target_compile_options($Name PRIVATE /W3)
endif()
"@
    Set-Content -Path "$Name\CMakeLists.txt" -Value $cmake_content -Encoding utf8

    # ── build.ps1 ─────────────────────────────────────────────────────────────
    $build_content = @"
# Build this project
`$CMAKE = "C:\Program Files\CMake\bin\cmake.exe"
if (-not (Test-Path `$CMAKE)) {
    `$found = (Get-Command cmake -ErrorAction SilentlyContinue)
    if (`$found) { `$CMAKE = `$found.Source }
}
if (-not `$CMAKE -or -not (Test-Path `$CMAKE)) {
    Write-Host "cmake not found. Install from https://cmake.org/download/" -ForegroundColor Red
    exit 1
}

`$config = if (`$args -contains "--dbg") { "Debug" } else { "Release" }

Write-Host "Building ($Name) [`$config]..." -ForegroundColor Cyan

if (-not (Test-Path build)) {
    & `$CMAKE -S . -B build -G "Visual Studio 17 2022" -A x64
    if (`$LASTEXITCODE -ne 0) { exit 1 }
}
& `$CMAKE --build build --config `$config
if (`$LASTEXITCODE -ne 0) { Write-Host "Build failed" -ForegroundColor Red; exit 1 }
Write-Host "Build succeeded -> build\`$config\$Name.exe" -ForegroundColor Green
"@
    Set-Content -Path "$Name\build.ps1" -Value $build_content -Encoding utf8

    # ── run.ps1 ───────────────────────────────────────────────────────────────
    $run_content = @"
# Build and run $Name
& "`$PSScriptRoot\build.ps1" @args
if (`$LASTEXITCODE -ne 0) { exit 1 }
`$config = if (`$args -contains "--dbg") { "Debug" } else { "Release" }
Write-Host "Starting server..." -ForegroundColor Cyan
& ".\build\`$config\$Name.exe"
Write-Host "Server stopped." -ForegroundColor Yellow
"@
    Set-Content -Path "$Name\run.ps1" -Value $run_content -Encoding utf8

    # ── .gitignore ────────────────────────────────────────────────────────────
    $gitignore_content = @"
build/
*.user
.vs/
"@
    Set-Content -Path "$Name\.gitignore" -Value $gitignore_content -Encoding utf8

    # ── src\main.cpp ─────────────────────────────────────────────────────────
    if ($template -eq "realtime") {
        $main_content = @'
#include <rtf/rtf.hpp>
#include <iostream>
#include <windows.h>

static rtf::Server* g_server = nullptr;
BOOL WINAPI on_ctrl(DWORD type) {
    if ((type == CTRL_C_EVENT || type == CTRL_CLOSE_EVENT) && g_server) {
        g_server->stop();
        return TRUE;
    }
    return FALSE;
}

// Message type IDs
namespace Msg {
    constexpr uint16_t PING      = 0x0001;
    constexpr uint16_t PONG      = 0x0002;
    constexpr uint16_t BROADCAST = 0x0010;
    constexpr uint16_t JOIN_ROOM = 0x0020;
}

int main() {
    rtf::Socket::wsa_init();
    SetConsoleCtrlHandler(on_ctrl, TRUE);

    rtf::ServerConfig cfg;
    cfg.port = 9000;

    rtf::Server      server(cfg);
    rtf::RoomManager rooms;
    rtf::Router      router;

    auto lobby = rooms.create("lobby");
    g_server   = &server;

    server.on_connect([&](std::shared_ptr<rtf::Connection> conn) {
        std::cout << "connect  id=" << conn->id() << "\n";
        lobby->join(conn);
    });

    server.on_disconnect([&](rtf::ConnectionId id) {
        std::cout << "disconn  id=" << id << "\n";
        rooms.leave_all(id);
    });

    // Ping -> Pong
    router.on(Msg::PING, [](auto conn, auto) {
        rtf::Message pong;
        pong.type = Msg::PONG;
        conn->send(pong);
    });

    // Broadcast to lobby
    router.on(Msg::BROADCAST, [&](auto, auto msg) {
        lobby->broadcast(msg);
    });

    server.on_message([&](auto conn, auto msg) {
        router.dispatch(std::move(conn), std::move(msg));
    });

    std::cout << "Real-time server on port " << cfg.port << "\n";
    std::cout << "Press Ctrl+C to stop\n";
    server.start();

    rtf::Socket::wsa_cleanup();
    return 0;
}
'@
    } else {
        # REST template (default)
        $main_content = @'
#include <rtf/http/http_server.hpp>
#include <rtf/http/json.hpp>
#include <rtf/net/socket.hpp>
#include <iostream>
#include <mutex>
#include <unordered_map>
#include <atomic>
#include <windows.h>

// -- Graceful shutdown --------------------------------------------------------
static rtf::HttpServer* g_app = nullptr;
BOOL WINAPI on_ctrl(DWORD type) {
    if ((type == CTRL_C_EVENT || type == CTRL_CLOSE_EVENT) && g_app) {
        std::cout << "\nShutting down...\n";
        g_app->stop();
        return TRUE;
    }
    return FALSE;
}

int main() {
    rtf::Socket::wsa_init();
    SetConsoleCtrlHandler(on_ctrl, TRUE);

    rtf::HttpConfig cfg;
    cfg.port         = 8000;
    cfg.cors_enabled = true;

    rtf::HttpServer app(cfg);
    g_app = &app;

    // -- In-memory store (replace with your database) -------------------------
    std::mutex store_mx;
    std::unordered_map<std::string, rtf::JsonValue> store;
    std::atomic<int> next_id{1};

    // -- Logger middleware -----------------------------------------------------
    app.use([](rtf::Request& req, rtf::Response&) -> bool {
        std::cout << req.method << " " << req.path << "\n";
        return true;
    });

    // -- Routes ----------------------------------------------------------------

    // GET /
    app.get("/", [](rtf::Request&, rtf::Response& res) {
        res.json(rtf::JsonValue::object({
            {"message", rtf::JsonValue("Welcome to your RTF backend!")},
            {"version", rtf::JsonValue("1.0.0")}
        }));
    });

    // GET /health
    app.get("/health", [](rtf::Request&, rtf::Response& res) {
        res.json(rtf::JsonValue::object({{"status", rtf::JsonValue("ok")}}));
    });

    // GET /api/items
    app.get("/api/items", [&](rtf::Request&, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        std::vector<rtf::JsonValue> arr;
        for (auto& [k, v] : store) arr.push_back(v);
        res.json(rtf::JsonValue(std::move(arr)));
    });

    // GET /api/items/:id
    app.get("/api/items/:id", [&](rtf::Request& req, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        auto it = store.find(req.param("id"));
        if (it == store.end()) {
            res.status(404).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("item not found")}
            }));
            return;
        }
        res.json(it->second);
    });

    // POST /api/items
    app.post("/api/items", [&](rtf::Request& req, rtf::Response& res) {
        if (!req.is_json()) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("Content-Type must be application/json")}
            }));
            return;
        }
        try {
            auto body = req.json();
            std::string id = std::to_string(next_id.fetch_add(1));
            body["id"] = rtf::JsonValue(id);
            std::lock_guard lk(store_mx);
            store[id] = body;
            res.status(201).json(body);
        } catch (const std::exception& e) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue(std::string(e.what()))}
            }));
        }
    });

    // PUT /api/items/:id
    app.put("/api/items/:id", [&](rtf::Request& req, rtf::Response& res) {
        try {
            auto body = req.json();
            std::lock_guard lk(store_mx);
            auto it = store.find(req.param("id"));
            if (it == store.end()) {
                res.status(404).json(rtf::JsonValue::object({
                    {"error", rtf::JsonValue("item not found")}
                }));
                return;
            }
            body["id"] = rtf::JsonValue(req.param("id"));
            it->second = body;
            res.json(it->second);
        } catch (const std::exception& e) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue(std::string(e.what()))}
            }));
        }
    });

    // DELETE /api/items/:id
    app.del("/api/items/:id", [&](rtf::Request& req, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        if (!store.erase(req.param("id"))) {
            res.status(404).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("item not found")}
            }));
            return;
        }
        res.no_content();
    });

    std::cout << "Server running -> http://localhost:" << cfg.port << "\n";
    std::cout << "Press Ctrl+C to stop\n\n";
    app.listen();

    rtf::Socket::wsa_cleanup();
    return 0;
}
'@
    }

    Set-Content -Path "$Name\src\main.cpp" -Value $main_content -Encoding utf8

    # ── Done ──────────────────────────────────────────────────────────────────
    Write-Ok ""
    Write-Ok "  Created project: $Name"
    Write-Ok ""
    Write-Bold "    cd $Name"
    Write-Bold "    rtf run         <- build and start server"
    Write-Ok ""
    Write-Info "  Files created:"
    Write-Host "    src/main.cpp    " -NoNewline -ForegroundColor White
    Write-Host "<- your application code" -ForegroundColor DarkGray
    Write-Host "    CMakeLists.txt  " -NoNewline -ForegroundColor White
    Write-Host "<- build config"         -ForegroundColor DarkGray
    Write-Host "    build.ps1       " -NoNewline -ForegroundColor White
    Write-Host "<- build script"         -ForegroundColor DarkGray
    Write-Host "    run.ps1         " -NoNewline -ForegroundColor White
    Write-Host "<- run script"           -ForegroundColor DarkGray
    Write-Host "    .gitignore"           -ForegroundColor White
    Write-Host ""
    exit 0
}

# =============================================================================
# COMMAND: build
# =============================================================================
if ($Command -eq "build") {
    $cfg = if ($dbg) { "Debug" } else { "Release" }
    Invoke-Build -Config $cfg | Out-Null
    exit 0
}

# =============================================================================
# COMMAND: run
# =============================================================================
if ($Command -eq "run") {
    $cfg = if ($dbg) { "Debug" } else { "Release" }
    $projName = Invoke-Build -Config $cfg

    $exe = "build\$cfg\$projName.exe"
    if (-not (Test-Path $exe)) {
        Write-Err "  Executable not found at $exe"
        exit 1
    }

    Write-Info ""
    Write-Info "  Starting server..."
    Write-Info ""
    & ".\$exe"
    Write-Warn "  Server stopped."
    exit 0
}

# =============================================================================
# COMMAND: clean
# =============================================================================
if ($Command -eq "clean") {
    if (Test-Path "build") {
        Remove-Item -Recurse -Force "build"
        Write-Ok "  Cleaned build directory."
    } else {
        Write-Warn "  Nothing to clean (build directory does not exist)."
    }
    exit 0
}

# =============================================================================
# COMMAND: version / --version
# =============================================================================
if ($Command -eq "version" -or $version) {
    Write-Bold "RTF Framework v$RTF_VERSION"
    exit 0
}

# =============================================================================
# COMMAND: help (default)
# =============================================================================
Write-Host ""
Write-Host "  RTF Framework CLI  " -ForegroundColor White -BackgroundColor DarkBlue
Write-Host "  v$RTF_VERSION  " -ForegroundColor Cyan
Write-Host ""
Write-Host "  USAGE" -ForegroundColor White
Write-Host "    rtf <command> [options]" -ForegroundColor Gray
Write-Host ""
Write-Host "  COMMANDS" -ForegroundColor White
Write-Host "    new <name>          " -NoNewline -ForegroundColor Cyan
Write-Host "Create a new RTF project (REST template by default)" -ForegroundColor Gray
Write-Host "    new <name> --rest   " -NoNewline -ForegroundColor Cyan
Write-Host "Create a REST API project" -ForegroundColor Gray
Write-Host "    new <name> --rt     " -NoNewline -ForegroundColor Cyan
Write-Host "Create a real-time WebSocket server project" -ForegroundColor Gray
Write-Host "    build               " -NoNewline -ForegroundColor Cyan
Write-Host "Build the current project (Release)" -ForegroundColor Gray
Write-Host "    build --dbg       " -NoNewline -ForegroundColor Cyan
Write-Host "Build in Debug mode" -ForegroundColor Gray
Write-Host "    run                 " -NoNewline -ForegroundColor Cyan
Write-Host "Build and run the current project" -ForegroundColor Gray
Write-Host "    run --dbg         " -NoNewline -ForegroundColor Cyan
Write-Host "Build and run in Debug mode" -ForegroundColor Gray
Write-Host "    clean               " -NoNewline -ForegroundColor Cyan
Write-Host "Remove the build directory" -ForegroundColor Gray
Write-Host "    version             " -NoNewline -ForegroundColor Cyan
Write-Host "Print RTF version" -ForegroundColor Gray
Write-Host "    help                " -NoNewline -ForegroundColor Cyan
Write-Host "Show this help screen" -ForegroundColor Gray
Write-Host ""
Write-Host "  EXAMPLES" -ForegroundColor White
Write-Host "    rtf new my-api" -ForegroundColor DarkGreen
Write-Host "    rtf new chat-server --rt" -ForegroundColor DarkGreen
Write-Host "    cd my-api && rtf run" -ForegroundColor DarkGreen
Write-Host ""
Write-Host "  INSTALL PATH" -ForegroundColor White
Write-Host "    RTF home : $RTF_HOME" -ForegroundColor Gray
Write-Host "    cmake    : $CMAKE" -ForegroundColor Gray
Write-Host ""
