#pragma once

#include "rtf/http/json.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

namespace rtf {

class Response {
public:
    Response();

    // ── Builder methods (return *this for chaining) ────────────────────────────

    /// Set HTTP status code (default 200).
    Response& status(int code);

    /// Set a response header.
    Response& header(std::string name, std::string value);

    /// Set body as JSON (sets Content-Type: application/json).
    Response& json(const JsonValue& val);

    /// Set body as plain text (sets Content-Type: text/plain).
    Response& text(std::string_view body);

    /// Set body as HTML (sets Content-Type: text/html).
    Response& html(std::string_view body);

    /// Set body as raw bytes (caller must set Content-Type separately).
    Response& send(std::string body);

    /// Send empty 204 No Content.
    Response& no_content();

    /// Issue a redirect.
    Response& redirect(std::string_view location, int code = 302);

    // ── Serialization ─────────────────────────────────────────────────────────

    /// Serialize to a raw HTTP/1.1 response string ready to send over the wire.
    std::string serialize() const;

    // ── Inspectors ────────────────────────────────────────────────────────────

    int  get_status() const noexcept { return status_code_; }
    bool is_sent()    const noexcept { return sent_; }
    void mark_sent()        noexcept { sent_ = true; }

private:
    int         status_code_{200};
    std::string body_;
    std::unordered_map<std::string, std::string> headers_;
    bool        sent_{false};

    static std::string reason_phrase(int code);
};

} // namespace rtf
