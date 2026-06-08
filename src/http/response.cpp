#include "rtf/http/response.hpp"

#include <stdexcept>
#include <string>

namespace rtf {

Response::Response() {
    headers_["Connection"] = "keep-alive";
}

Response& Response::status(int code) {
    status_code_ = code;
    return *this;
}

Response& Response::header(std::string name, std::string value) {
    headers_[std::move(name)] = std::move(value);
    return *this;
}

Response& Response::json(const JsonValue& val) {
    body_ = val.dump();
    headers_["Content-Type"] = "application/json";
    return *this;
}

Response& Response::text(std::string_view body) {
    body_ = std::string(body);
    headers_["Content-Type"] = "text/plain";
    return *this;
}

Response& Response::html(std::string_view body) {
    body_ = std::string(body);
    headers_["Content-Type"] = "text/html; charset=utf-8";
    return *this;
}

Response& Response::send(std::string body) {
    body_ = std::move(body);
    return *this;
}

Response& Response::no_content() {
    status_code_ = 204;
    body_.clear();
    headers_.erase("Content-Type");
    return *this;
}

Response& Response::redirect(std::string_view location, int code) {
    status_code_ = code;
    headers_["Location"] = std::string(location);
    body_.clear();
    return *this;
}

std::string Response::serialize() const {
    std::string out;
    out.reserve(256 + body_.size());

    // Status line
    out += "HTTP/1.1 ";
    out += std::to_string(status_code_);
    out += ' ';
    out += reason_phrase(status_code_);
    out += "\r\n";

    // Content-Length
    out += "Content-Length: ";
    out += std::to_string(body_.size());
    out += "\r\n";

    // Other headers
    for (const auto& [name, value] : headers_) {
        out += name;
        out += ": ";
        out += value;
        out += "\r\n";
    }

    out += "\r\n";
    out += body_;

    return out;
}

// static
std::string Response::reason_phrase(int code) {
    switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 422: return "Unprocessable Entity";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default:  return "Unknown";
    }
}

} // namespace rtf
