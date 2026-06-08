#include "rtf/http/request.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>

namespace rtf {

// ── Request member functions ──────────────────────────────────────────────────

std::string Request::header(std::string_view name) const {
    // Header names are already stored lowercase
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    auto it = headers.find(lower);
    if (it == headers.end()) return {};
    return it->second;
}

std::string Request::param(std::string_view name) const {
    auto it = params.find(std::string(name));
    if (it == params.end()) return {};
    return it->second;
}

std::string Request::query_param(std::string_view name) const {
    auto it = query.find(std::string(name));
    if (it == query.end()) return {};
    return it->second;
}

JsonValue Request::json() const {
    return JsonValue::parse(body);
}

bool Request::is_json() const {
    auto ct = header("content-type");
    return ct.find("application/json") != std::string::npos;
}

// ── URL decode ────────────────────────────────────────────────────────────────

std::string url_decode(std::string_view s) {
    std::string result;
    result.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+') {
            result += ' ';
        } else if (c == '%' && i + 2 < s.size()) {
            char h1 = s[i + 1];
            char h2 = s[i + 2];
            auto hex_val = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            int hi = hex_val(h1);
            int lo = hex_val(h2);
            if (hi >= 0 && lo >= 0) {
                result += static_cast<char>((hi << 4) | lo);
                i += 2;
            } else {
                result += c;
            }
        } else {
            result += c;
        }
    }
    return result;
}

// ── Query string parser ───────────────────────────────────────────────────────

std::unordered_map<std::string, std::string> parse_query_string(std::string_view qs) {
    std::unordered_map<std::string, std::string> result;
    size_t i = 0;
    while (i <= qs.size()) {
        size_t amp = qs.find('&', i);
        if (amp == std::string_view::npos) amp = qs.size();
        std::string_view pair = qs.substr(i, amp - i);
        if (!pair.empty()) {
            size_t eq = pair.find('=');
            std::string key, val;
            if (eq == std::string_view::npos) {
                key = url_decode(pair);
            } else {
                key = url_decode(pair.substr(0, eq));
                val = url_decode(pair.substr(eq + 1));
            }
            if (!key.empty())
                result[std::move(key)] = std::move(val);
        }
        i = amp + 1;
    }
    return result;
}

// ── HTTP request parser ───────────────────────────────────────────────────────

std::optional<Request> parse_http_request(const std::string& raw) {
    // Look for end of headers
    const std::string header_terminator = "\r\n\r\n";
    auto header_end_pos = raw.find(header_terminator);
    if (header_end_pos == std::string::npos)
        return std::nullopt; // incomplete

    std::string_view header_block(raw.data(), header_end_pos);

    Request req;

    // ── Request line ──────────────────────────────────────────────────────────
    auto crlf = header_block.find("\r\n");
    if (crlf == std::string_view::npos)
        throw std::runtime_error("malformed HTTP request: missing CRLF after request line");

    std::string_view req_line = header_block.substr(0, crlf);

    // METHOD
    auto sp1 = req_line.find(' ');
    if (sp1 == std::string_view::npos)
        throw std::runtime_error("malformed HTTP request line: missing method");
    req.method = std::string(req_line.substr(0, sp1));

    // PATH (and query string)
    auto sp2 = req_line.find(' ', sp1 + 1);
    if (sp2 == std::string_view::npos)
        throw std::runtime_error("malformed HTTP request line: missing path");
    std::string_view full_path = req_line.substr(sp1 + 1, sp2 - sp1 - 1);

    auto qmark = full_path.find('?');
    if (qmark == std::string_view::npos) {
        req.path         = url_decode(full_path);
        req.query_string = "";
    } else {
        req.path         = url_decode(full_path.substr(0, qmark));
        req.query_string = std::string(full_path.substr(qmark + 1));
        req.query        = parse_query_string(req.query_string);
    }

    // VERSION
    req.version = std::string(req_line.substr(sp2 + 1));

    // ── Headers ───────────────────────────────────────────────────────────────
    std::string_view headers_sv = header_block.substr(crlf + 2); // skip first CRLF
    size_t pos = 0;
    while (pos < headers_sv.size()) {
        auto next_crlf = headers_sv.find("\r\n", pos);
        if (next_crlf == std::string_view::npos)
            next_crlf = headers_sv.size();
        std::string_view line = headers_sv.substr(pos, next_crlf - pos);
        if (line.empty()) break;

        auto colon = line.find(':');
        if (colon == std::string_view::npos)
            throw std::runtime_error("malformed HTTP header line");

        std::string name(line.substr(0, colon));
        std::string_view value_sv = line.substr(colon + 1);

        // Trim leading whitespace from value
        while (!value_sv.empty() && (value_sv.front() == ' ' || value_sv.front() == '\t'))
            value_sv.remove_prefix(1);
        // Trim trailing whitespace
        while (!value_sv.empty() && (value_sv.back() == ' ' || value_sv.back() == '\t'))
            value_sv.remove_suffix(1);

        // Lowercase header name
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c){ return static_cast<char>(std::tolower(c)); });

        req.headers[std::move(name)] = std::string(value_sv);
        pos = (next_crlf == headers_sv.size()) ? next_crlf : next_crlf + 2;
    }

    // ── Body ──────────────────────────────────────────────────────────────────
    size_t body_offset = header_end_pos + header_terminator.size();
    size_t content_length = 0;

    auto cl_it = req.headers.find("content-length");
    if (cl_it != req.headers.end()) {
        try {
            content_length = static_cast<size_t>(std::stoull(cl_it->second));
        } catch (...) {
            throw std::runtime_error("malformed Content-Length header");
        }
    }

    if (content_length > 0) {
        size_t available = raw.size() - body_offset;
        if (available < content_length)
            return std::nullopt; // body incomplete
        req.body = raw.substr(body_offset, content_length);
    }

    return req;
}

} // namespace rtf
