#pragma once

#include "rtf/http/request.hpp"
#include "rtf/http/response.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rtf {

class HttpRouter {
public:
    using Handler    = std::function<void(Request&, Response&)>;
    using Middleware = std::function<bool(Request&, Response&)>; // false → stop chain

    // ── Route registration ────────────────────────────────────────────────────

    void get    (std::string_view path, Handler h);
    void post   (std::string_view path, Handler h);
    void put    (std::string_view path, Handler h);
    void del    (std::string_view path, Handler h);    // DELETE
    void patch  (std::string_view path, Handler h);
    void options(std::string_view path, Handler h);

    /// Global middleware: runs before every handler. Return false to abort.
    void use(Middleware m);

    /// Attempt to dispatch req to a registered route.
    /// Populates req.params with path parameters extracted from the matched route.
    /// Returns true if a handler was invoked, false if no route matched.
    /// Sets response status 405 when the path matches but the method does not.
    bool dispatch(Request& req, Response& res) const;

private:
    struct Route {
        std::string              method;
        std::string              pattern;   // e.g. "/users/:id/posts/:postId"
        std::vector<std::string> segments;  // pattern split on '/'
        Handler                  handler;
    };

    std::vector<Route>      routes_;
    std::vector<Middleware> middlewares_;

    void add_route(std::string_view method, std::string_view path, Handler h);

    /// Returns true if pattern_segs matches actual_segs.
    /// Populates params with any :name captures.
    static bool match_path(
        const std::vector<std::string>& pattern_segs,
        const std::vector<std::string>& actual_segs,
        std::unordered_map<std::string, std::string>& params);

    /// Split a path string on '/', dropping empty leading segment.
    static std::vector<std::string> split_path(std::string_view path);
};

} // namespace rtf
