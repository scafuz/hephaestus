#pragma once

// WebSocket transport for the UI protocol. IXWebSocket runs its own network
// threads; this class only queues events for the control thread, which drains
// them and replies. No engine or protocol state is touched from network threads.

#include <ixwebsocket/IXWebSocketServer.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hep::cli {

class LanGate;

class WsServer {
public:
    using Client = std::weak_ptr<ix::WebSocket>;

    struct Event {
        enum class Kind { Open, Message, Close } kind;
        Client client;
        std::string text;
    };

    // token: required in the connection URL (?token=...), see control::uriHasToken.
    // lan: also serve the UI over HTTP, accept the device's own pages and paired
    // clients (?client=...), and let ?pair=1 connections pair. Must outlive the server.
    WsServer(const std::string& host, int port, std::string token, LanGate* lan = nullptr);
    ~WsServer();
    WsServer(const WsServer&) = delete;
    WsServer& operator=(const WsServer&) = delete;

    // Returns an error message, empty on success.
    std::string start();
    void stop();
    int port() { return server_->getPort(); }

    // Also closes pairing connections that outstayed their time.
    std::vector<Event> drain();
    std::size_t droppedEvents() const;

    // Skips clients whose send buffer is full (they stopped reading) unless
    // `essential`; a client stuck over the limit for long is closed.
    static void send(const Client& client, const std::string& text, bool essential = true);

    // Closes the open connections of a paired client (it was revoked).
    void closeClient(const std::string& id);

private:
    // Returns false if the message was refused (queue over its byte budget).
    bool push(Event event);
    // What a connection may do, decided when it opens.
    enum class Role { None, Protocol, Pairing };
    struct Connection {
        std::atomic<Role> role{Role::None};
        std::string ip;
        std::string origin;
        std::string client; // the paired client it belongs to, if any
    };
    struct Tracked {
        Client client;
        std::chrono::steady_clock::time_point since;
        std::string id;
    };
    void onMessage(const Client& weak, const ix::WebSocketMessagePtr& msg, Connection& conn);
    Role admit(const ix::WebSocketMessagePtr& msg, Connection& conn) const;
    bool track(const Client& weak, const Connection& conn); // false: too many pairing connections
    void sweep();

    std::unique_ptr<ix::WebSocketServer> server_; // an ix::HttpServer with a LanGate
    LanGate* lan_;
    std::string token_;
    mutable std::mutex mutex_;
    std::vector<Event> inbox_;
    std::size_t queuedBytes_ = 0;
    std::size_t dropped_ = 0;
    std::vector<Tracked> pairing_; // LAN: connections that may only pair, few and short-lived
    std::vector<Tracked> paired_;  // LAN: connections of paired clients, closed when revoked
    bool started_ = false;
};

} // namespace hep::cli
