#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

#include "rtf/net/connection.hpp"
#include "rtf/protocol/message.hpp"

namespace rtf {

/// Routes incoming messages to registered per-type handlers.
class Router {
public:
    using Handler = std::function<void(std::shared_ptr<Connection>, Message)>;

    /// Register a handler for the given message type.
    /// Replaces any previously registered handler for that type.
    void on(uint16_t type, Handler h);

    /// Dispatch `msg` to the handler registered for msg.type.
    /// Falls through silently if no handler is registered.
    void dispatch(std::shared_ptr<Connection> conn, Message msg) const;

private:
    std::unordered_map<uint16_t, Handler> handlers_;
};

} // namespace rtf
