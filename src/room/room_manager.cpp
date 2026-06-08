#include "rtf/room/room_manager.hpp"

namespace rtf {

// ── Room ──────────────────────────────────────────────────────────────────────

Room::Room(RoomId id, std::string name)
    : id_(id)
    , name_(std::move(name))
{}

RoomId Room::id() const noexcept { return id_; }

const std::string& Room::name() const noexcept { return name_; }

void Room::join(std::shared_ptr<Connection> conn) {
    std::lock_guard lk(mutex_);
    members_[conn->id()] = conn;
}

void Room::leave(ConnectionId cid) {
    std::lock_guard lk(mutex_);
    members_.erase(cid);
}

void Room::broadcast(const Message& msg) {
    std::lock_guard lk(mutex_);
    for (auto it = members_.begin(); it != members_.end(); ) {
        auto conn = it->second.lock();
        if (!conn || !conn->alive()) {
            it = members_.erase(it); // sweep expired entries
        } else {
            conn->send(msg);
            // Note: flush() is called by the I/O thread; we only enqueue here.
            ++it;
        }
    }
}

size_t Room::size() const {
    std::lock_guard lk(mutex_);
    return members_.size();
}

// ── RoomManager ───────────────────────────────────────────────────────────────

std::shared_ptr<Room> RoomManager::create(std::string name) {
    const RoomId id = next_id_.fetch_add(1, std::memory_order_relaxed);
    auto room = std::make_shared<Room>(id, std::move(name));
    std::lock_guard lk(mutex_);
    rooms_.emplace(id, room);
    return room;
}

std::shared_ptr<Room> RoomManager::get(RoomId id) const {
    std::lock_guard lk(mutex_);
    auto it = rooms_.find(id);
    return (it != rooms_.end()) ? it->second : nullptr;
}

void RoomManager::destroy(RoomId id) {
    std::lock_guard lk(mutex_);
    rooms_.erase(id);
}

void RoomManager::leave_all(ConnectionId cid) {
    std::lock_guard lk(mutex_);
    for (auto& [rid, room] : rooms_) {
        room->leave(cid);
    }
}

} // namespace rtf
