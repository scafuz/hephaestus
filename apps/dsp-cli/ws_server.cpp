#include "ws_server.hpp"

#include "hep/control/protocol.hpp"

#include <iostream>

namespace hep::cli {
namespace {

// An asset.import carries a whole file in base64: the store accepts 32 MB, i.e.
// about 43 MB of text. Loopback only and token-protected, so the cap is about
// mistakes, not hostile peers.
constexpr std::size_t kMaxMessageBytes = 48 * 1024 * 1024;
constexpr std::size_t kMaxConnections = 8;
constexpr std::size_t kMaxQueuedBytes = 64 * 1024 * 1024; // all clients, between two control-thread polls
constexpr std::size_t kMaxSendBuffer = 1024 * 1024;    // per client: beyond this it is not reading
constexpr std::uint16_t kPolicyViolation = 1008;

void reject(const WsServer::Client& weak, const char* reason) {
    if (const auto c = weak.lock()) c->close(kPolicyViolation, reason);
}

} // namespace

WsServer::WsServer(const std::string& host, int port, std::string token)
    : server_(port, host, ix::SocketServer::kDefaultTcpBacklog, kMaxConnections), token_(std::move(token)) {
    server_.setMaxMessageSize(kMaxMessageBytes);
    server_.disablePerMessageDeflate();
    server_.setOnConnectionCallback([this](std::weak_ptr<ix::WebSocket> weak, std::shared_ptr<ix::ConnectionState>) {
        if (const auto ws = weak.lock()) {
            ws->setOnMessageCallback([this, weak](const ix::WebSocketMessagePtr& msg) { onMessage(weak, msg); });
        }
    });
}

// IXWebSocket network thread.
void WsServer::onMessage(const Client& weak, const ix::WebSocketMessagePtr& msg) {
    switch (msg->type) {
    case ix::WebSocketMessageType::Open: {
        const auto origin = msg->openInfo.headers.find("Origin");
        const std::string value = origin != msg->openInfo.headers.end() ? origin->second : "";
        if (!control::isAllowedOrigin(value)) {
            std::cerr << "serve: rejected connection from origin '" << value << "'\n";
            return reject(weak, "origin not allowed");
        }
        if (!control::uriHasToken(msg->openInfo.uri, token_)) {
            std::cerr << "serve: rejected connection without a valid token\n";
            return reject(weak, "token required");
        }
        push({Event::Kind::Open, weak, {}});
        break;
    }
    case ix::WebSocketMessageType::Message:
        if (!msg->binary && !push({Event::Kind::Message, weak, msg->str})) reject(weak, "too many messages");
        break;
    case ix::WebSocketMessageType::Close: push({Event::Kind::Close, weak, {}}); break;
    default: break;
    }
}

WsServer::~WsServer() { stop(); }

std::string WsServer::start() {
    const auto [ok, error] = server_.listen();
    if (!ok) return error;
    started_ = true; // stop() must run even if start() fails half way
    server_.start();
    return {};
}

void WsServer::stop() {
    if (started_) {
        server_.stop();
        started_ = false;
    }
}

bool WsServer::push(Event event) {
    const std::lock_guard lock(mutex_);
    // Open/Close are tiny and must never be lost; only payloads count.
    if (event.kind == Event::Kind::Message && queuedBytes_ + event.text.size() > kMaxQueuedBytes) {
        ++dropped_;
        return false;
    }
    queuedBytes_ += event.text.size();
    inbox_.push_back(std::move(event));
    return true;
}

std::vector<WsServer::Event> WsServer::drain() {
    const std::lock_guard lock(mutex_);
    std::vector<Event> out;
    out.swap(inbox_);
    queuedBytes_ = 0;
    return out;
}

std::size_t WsServer::droppedEvents() const {
    const std::lock_guard lock(mutex_);
    return dropped_;
}

void WsServer::send(const Client& client, const std::string& text, bool essential) {
    const auto ws = client.lock();
    if (!ws) return;
    if (ws->bufferedAmount() > kMaxSendBuffer) {
        if (essential) ws->close(kPolicyViolation, "client not reading");
        return; // telemetry is dropped for a slow client; it catches up with the next frame
    }
    ws->sendText(text);
}

} // namespace hep::cli
