#include "rtf/http/http_router.hpp"

#include <algorithm>
#include <stdexcept>

namespace rtf {

// ── Internal helpers ──────────────────────────────────────────────────────────

// static
std::vector<std::string> HttpRouter::split_path(std::string_view path) {
    std::vector<std::string> segs;
    size_t start = 0;
    // Skip leading slash
    if (!path.empty() && path[0] == '/') start = 1;
    while (start <= path.size()) {
        size_t slash = path.find('/', start);
        if (slash == std::string_view::npos) slash = path.size();
        std::string_view seg = path.substr(start, slash - start);
        if (!seg.empty())
            segs.emplace_back(seg);
        start = slash + 1;
    }
    return segs;
}

// static
bool HttpRouter::match_path(
    const std::vector<std::string>& pattern_segs,
    const std::vector<std::string>& actual_segs,
    std::unordered_map<std::string, std::string>& params)
{
    // Handle wildcard '*' as the last pattern segment
    bool has_wildcard = !pattern_segs.empty() && pattern_segs.back() == "*";
    size_t fixed_count = has_wildcard ? pattern_segs.size() - 1 : pattern_segs.size();

    if (has_wildcard) {
        if (actual_segs.size() < fixed_count) return false;
    } else {
        if (actual_segs.size() != pattern_segs.size()) return false;
    }

    std::unordered_map<std::string, std::string> captured;
    for (size_t i = 0; i < fixed_count; ++i) {
        const std::string& pseg = pattern_segs[i];
        const std::string& aseg = actual_segs[i];
        if (pseg.empty()) continue;
        if (pseg[0] == ':') {
            // Named parameter
            captured[pseg.substr(1)] = aseg;
        } else if (pseg != aseg) {
            return false;
        }
    }
    params = std::move(captured);
    return true;
}

// ── Route registration ────────────────────────────────────────────────────────

void HttpRouter::add_route(std::string_view method, std::string_view path, Handler h) {
    Route r;
    r.method   = std::string(method);
    r.pattern  = std::string(path);
    r.segments = split_path(path);
    r.handler  = std::move(h);
    routes_.push_back(std::move(r));
}

void HttpRouter::get    (std::string_view path, Handler h) { add_route("GET",     path, std::move(h)); }
void HttpRouter::post   (std::string_view path, Handler h) { add_route("POST",    path, std::move(h)); }
void HttpRouter::put    (std::string_view path, Handler h) { add_route("PUT",     path, std::move(h)); }
void HttpRouter::del    (std::string_view path, Handler h) { add_route("DELETE",  path, std::move(h)); }
void HttpRouter::patch  (std::string_view path, Handler h) { add_route("PATCH",   path, std::move(h)); }
void HttpRouter::options(std::string_view path, Handler h) { add_route("OPTIONS", path, std::move(h)); }

void HttpRouter::use(Middleware m) {
    middlewares_.push_back(std::move(m));
}

// ── Dispatch ──────────────────────────────────────────────────────────────────

bool HttpRouter::dispatch(Request& req, Response& res) const {
    auto actual_segs = split_path(req.path);

    // Find all routes where the path matches
    bool path_matched = false;
    const Route* matched_route = nullptr;

    for (const auto& route : routes_) {
        std::unordered_map<std::string, std::string> captured;
        if (match_path(route.segments, actual_segs, captured)) {
            path_matched = true;
            if (route.method == req.method) {
                matched_route = &route;
                req.params    = std::move(captured);
                break;
            }
        }
    }

    if (!matched_route) {
        if (path_matched)
            res.status(405); // Method Not Allowed
        return false;
    }

    // Run middlewares
    for (const auto& mw : middlewares_) {
        if (!mw(req, res))
            return true; // middleware short-circuited
    }

    // Invoke handler
    matched_route->handler(req, res);
    return true;
}

} // namespace rtf
