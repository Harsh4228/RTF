#pragma once

#include "rtf/http/json.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace rtf {

class Request {
public:
    std::string method;         // "GET", "POST", …
    std::string path;           // "/api/users/123" (no query string)
    std::string query_string;   // "page=1&limit=10"
    std::string version;        // "HTTP/1.1"
    std::string body;

    std::unordered_map<std::string, std::string> headers;      // lowercase names
    std::unordered_map<std::string, std::string> params;       // path params from router
    std::unordered_map<std::string, std::string> query;        // parsed query params

    // ── Accessors ─────────────────────────────────────────────────────────────

    /// Get a header value (names are already stored lowercase).
    /// Returns empty string if header not present.
    std::string header(std::string_view name) const;

    /// Get a path parameter (set by the router).
    std::string param(std::string_view name) const;

    /// Get a query string parameter.
    std::string query_param(std::string_view name) const;

    /// Parse body as JSON. Throws std::runtime_error if body is not valid JSON.
    JsonValue json() const;

    /// Returns true if Content-Type contains "application/json".
    bool is_json() const;
};

// ── Free functions ────────────────────────────────────────────────────────────

/// Parse a raw HTTP/1.1 request from a string.
/// Returns nullopt if the request is incomplete (need more data).
/// Throws std::runtime_error on malformed input.
std::optional<Request> parse_http_request(const std::string& raw);

/// URL-decode a percent-encoded string (%20 → space, + → space, etc.).
std::string url_decode(std::string_view s);

/// Parse "key=val&key2=val2" into a map.
std::unordered_map<std::string, std::string> parse_query_string(std::string_view qs);

} // namespace rtf
