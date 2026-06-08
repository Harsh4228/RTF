#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>

#include "rtf/http/http_server.hpp"
#include "rtf/http/json.hpp"
#include "rtf/net/socket.hpp"

#include <atomic>
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_map>

// ── In-memory user store ──────────────────────────────────────────────────────

struct User {
    std::string id;
    std::string name;
    std::string email;
};

int main() {
    rtf::Socket::wsa_init();

    rtf::HttpConfig cfg;
    cfg.port         = 8080;
    cfg.cors_enabled = true;

    rtf::HttpServer app(cfg);

    // In-memory store + its mutex
    std::mutex                             store_mx;
    std::unordered_map<std::string, User>  users;
    std::atomic<int>                       next_id{1};

    // Seed data
    users["1"] = {"1", "Alice", "alice@example.com"};
    users["2"] = {"2", "Bob",   "bob@example.com"};
    next_id    = 3;

    // ── GET /health ───────────────────────────────────────────────────────────
    app.get("/health", [](rtf::Request&, rtf::Response& res) {
        res.json(rtf::JsonValue::object({
            {"status", rtf::JsonValue("ok")}
        }));
    });

    // ── GET /api/users ────────────────────────────────────────────────────────
    app.get("/api/users", [&](rtf::Request&, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        std::vector<rtf::JsonValue> arr;
        arr.reserve(users.size());
        for (const auto& [id, u] : users) {
            arr.push_back(rtf::JsonValue::object({
                {"id",    rtf::JsonValue(u.id)},
                {"name",  rtf::JsonValue(u.name)},
                {"email", rtf::JsonValue(u.email)}
            }));
        }
        res.json(rtf::JsonValue(std::move(arr)));
    });

    // ── GET /api/users/:id ────────────────────────────────────────────────────
    app.get("/api/users/:id", [&](rtf::Request& req, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        auto it = users.find(req.param("id"));
        if (it == users.end()) {
            res.status(404).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("user not found")}
            }));
            return;
        }
        const auto& u = it->second;
        res.json(rtf::JsonValue::object({
            {"id",    rtf::JsonValue(u.id)},
            {"name",  rtf::JsonValue(u.name)},
            {"email", rtf::JsonValue(u.email)}
        }));
    });

    // ── POST /api/users ───────────────────────────────────────────────────────
    app.post("/api/users", [&](rtf::Request& req, rtf::Response& res) {
        if (!req.is_json()) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("Content-Type must be application/json")}
            }));
            return;
        }
        rtf::JsonValue body;
        try {
            body = req.json();
        } catch (...) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("invalid JSON")}
            }));
            return;
        }
        if (!body.contains("name") || !body.contains("email")) {
            res.status(422).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("name and email are required")}
            }));
            return;
        }
        std::lock_guard lk(store_mx);
        std::string id = std::to_string(next_id.fetch_add(1));
        users[id] = {id, body["name"].as_string(), body["email"].as_string()};
        res.status(201).json(rtf::JsonValue::object({
            {"id",    rtf::JsonValue(id)},
            {"name",  rtf::JsonValue(users[id].name)},
            {"email", rtf::JsonValue(users[id].email)}
        }));
    });

    // ── PUT /api/users/:id ────────────────────────────────────────────────────
    app.put("/api/users/:id", [&](rtf::Request& req, rtf::Response& res) {
        rtf::JsonValue body;
        try {
            body = req.json();
        } catch (...) {
            res.status(400).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("invalid JSON")}
            }));
            return;
        }
        std::lock_guard lk(store_mx);
        auto it = users.find(req.param("id"));
        if (it == users.end()) {
            res.status(404).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("user not found")}
            }));
            return;
        }
        if (body.contains("name"))  it->second.name  = body["name"].as_string();
        if (body.contains("email")) it->second.email = body["email"].as_string();
        res.json(rtf::JsonValue::object({
            {"id",    rtf::JsonValue(it->second.id)},
            {"name",  rtf::JsonValue(it->second.name)},
            {"email", rtf::JsonValue(it->second.email)}
        }));
    });

    // ── DELETE /api/users/:id ─────────────────────────────────────────────────
    app.del("/api/users/:id", [&](rtf::Request& req, rtf::Response& res) {
        std::lock_guard lk(store_mx);
        auto it = users.find(req.param("id"));
        if (it == users.end()) {
            res.status(404).json(rtf::JsonValue::object({
                {"error", rtf::JsonValue("user not found")}
            }));
            return;
        }
        users.erase(it);
        res.no_content();
    });

    // ── Banner ────────────────────────────────────────────────────────────────
    std::cout << "REST API server listening on http://localhost:8080\n"
              << "  GET    /health\n"
              << "  GET    /api/users\n"
              << "  GET    /api/users/:id\n"
              << "  POST   /api/users\n"
              << "  PUT    /api/users/:id\n"
              << "  DELETE /api/users/:id\n"
              << std::flush;

    app.listen();

    rtf::Socket::wsa_cleanup();
    return 0;
}
