#pragma once

// WebSocket transport for the UI protocol. IXWebSocket runs its own network
// threads; this class only queues events for the control thread, which drains
// them and replies. No engine or protocol state is touched from network threads.

#include <ixwebsocket/IXWebSocketServer.h>

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hep::cli {

class WsServer {
public:
    using Client = std::weak_ptr<ix::WebSocket>;

    struct Event {
        enum class Kind { Open, Message, Close } kind;
        Client client;
        std::string text;
    };

    // token: required in the connection URL (?token=...), see control::uriHasToken.
    WsServer(const std::string& host, int port, std::string token);
    ~WsServer();
    WsServer(const WsServer&) = delete;
    WsServer& operator=(const WsServer&) = delete;

    // Returns an error message, empty on success.
    std::string start();
    void stop();
    int port() { return server_.getPort(); }

    std::vector<Event> drain();
    std::size_t droppedEvents() const;

    // Skips clients whose send buffer is full (they stopped reading) unless
    // `essential`; a client stuck over the limit for long is closed.
    static void send(const Client& client, const std::string& text, bool essential = true);

private:
    // Returns false if the message was refused (queue over its byte budget).
    bool push(Event event);
    void onMessage(const Client& weak, const ix::WebSocketMessagePtr& msg);

    ix::WebSocketServer server_;
    std::string token_;
    mutable std::mutex mutex_;
    std::vector<Event> inbox_;
    std::size_t queuedBytes_ = 0;
    std::size_t dropped_ = 0;
    bool started_ = false;
};

} // namespace hep::cli
