#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "rtf/net/connection.hpp"
#include "rtf/protocol/message.hpp"

namespace rtf {

using RoomId = uint32_t;

// ─────────────────────────────────────────────────────────────────────────────

class Room {
public:
    explicit Room(RoomId id, std::string name);

    [[nodiscard]] RoomId             id()   const noexcept;
    [[nodiscard]] const std::string& name() const noexcept;

    /// Add a connection to this room.
    void join(std::shared_ptr<Connection> conn);

    /// Remove the connection with the given id from this room.
    void leave(ConnectionId cid);

    /// Send `msg` to every live member of the room.
    void broadcast(const Message& msg);

    /// Current number of members (including expired weak_ptrs until swept).
    [[nodiscard]] size_t size() const;

private:
    RoomId      id_;
    std::string name_;

    mutable std::mutex mutex_;
    std::unordered_map<ConnectionId, std::weak_ptr<Connection>> members_;
};

// ─────────────────────────────────────────────────────────────────────────────

class RoomManager {
public:
    /// Create a new room with the given name and return it.
    std::shared_ptr<Room> create(std::string name);

    /// Look up a room by id.  Returns nullptr if not found.
    [[nodiscard]] std::shared_ptr<Room> get(RoomId id) const;

    /// Destroy a room.
    void destroy(RoomId id);

    /// Remove a connection from every room it is in.
    void leave_all(ConnectionId cid);

private:
    mutable std::mutex mutex_;
    std::unordered_map<RoomId, std::shared_ptr<Room>> rooms_;
    std::atomic<RoomId> next_id_{1};
};

} // namespace rtf
