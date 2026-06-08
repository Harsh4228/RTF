#include "rtf/rtf.hpp"

#include <iostream>

int main() {
    rtf::Socket::wsa_init();

    rtf::ServerConfig cfg;
    cfg.port = 7000;

    rtf::Server server(cfg);

    server.on_connect([](std::shared_ptr<rtf::Connection> conn) {
        std::cout << "[echo] Client " << conn->id() << " connected\n";
    });

    server.on_disconnect([](rtf::ConnectionId id) {
        std::cout << "[echo] Client " << id << " disconnected\n";
    });

    server.on_message([](std::shared_ptr<rtf::Connection> conn,
                         rtf::Message msg) {
        std::cout << "[echo] Client " << conn->id()
                  << " sent type=" << msg.type
                  << " len=" << msg.payload.size() << " — echoing back\n";
        conn->send(msg);
    });

    std::cout << "[echo] Echo server listening on port 7000\n";
    server.start(); // blocks until server.stop() is called
}
