#include "rtf/rtf.hpp"

#include <iostream>
#include <string>

// Message type constants
static constexpr uint16_t MSG_JOIN  = 1; // server → clients: "X joined"
static constexpr uint16_t MSG_CHAT  = 2; // client → server: chat text
static constexpr uint16_t MSG_LEAVE = 3; // server → clients: "X left"

int main() {
    rtf::Socket::wsa_init();

    rtf::ServerConfig cfg;
    cfg.port = 7001;

    rtf::Server      server(cfg);
    rtf::RoomManager room_manager;
    rtf::Router      router;

    // Create the default "lobby" room.
    auto lobby = room_manager.create("lobby");

    // ── on_connect ───────────────────────────────────────────────────────────
    server.on_connect([&lobby, &room_manager](
            std::shared_ptr<rtf::Connection> conn) {

        std::cout << "[chat] Client " << conn->id() << " connected\n";

        lobby->join(conn);

        // Broadcast "X joined" to all room members.
        const std::string text = "Client " + std::to_string(conn->id()) + " joined";
        rtf::Serializer s;
        s.write_string(text);

        rtf::Message join_msg;
        join_msg.type    = MSG_JOIN;
        join_msg.payload = s.take();

        lobby->broadcast(join_msg);
    });

    // ── on_disconnect ────────────────────────────────────────────────────────
    server.on_disconnect([&lobby, &room_manager](rtf::ConnectionId id) {
        std::cout << "[chat] Client " << id << " disconnected\n";

        // Broadcast "X left" before removing.
        const std::string text = "Client " + std::to_string(id) + " left";
        rtf::Serializer s;
        s.write_string(text);

        rtf::Message leave_msg;
        leave_msg.type    = MSG_LEAVE;
        leave_msg.payload = s.take();

        lobby->broadcast(leave_msg);

        room_manager.leave_all(id);
    });

    // ── MSG_CHAT handler ─────────────────────────────────────────────────────
    router.on(MSG_CHAT, [&lobby](std::shared_ptr<rtf::Connection> conn,
                                  rtf::Message msg) {
        // Read the chat text sent by the client.
        rtf::Deserializer d(msg.payload);
        const std::string text = d.read_string();
        if (!d.ok()) return;

        std::cout << "[chat] Client " << conn->id() << " says: " << text << "\n";

        // Re-broadcast the raw message to all lobby members.
        lobby->broadcast(msg);
    });

    // ── Wire router into server ──────────────────────────────────────────────
    server.on_message([&router](std::shared_ptr<rtf::Connection> conn,
                                rtf::Message msg) {
        router.dispatch(std::move(conn), std::move(msg));
    });

    std::cout << "[chat] Chat-room server listening on port 7001\n";
    server.start(); // blocks until server.stop() is called
}
