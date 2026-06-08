#include "rtf/routing/router.hpp"

namespace rtf {

void Router::on(uint16_t type, Handler h) {
    handlers_[type] = std::move(h);
}

void Router::dispatch(std::shared_ptr<Connection> conn, Message msg) const {
    auto it = handlers_.find(msg.type);
    if (it == handlers_.end()) return; // no handler registered — fall through
    it->second(std::move(conn), std::move(msg));
}

} // namespace rtf
