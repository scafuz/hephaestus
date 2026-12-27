#include "editor_server.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>

namespace hep::plugin {
namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(10);
constexpr auto kTelemetryInterval = std::chrono::milliseconds(66); // ~15 Hz, as dsp-cli serve

} // namespace

EditorServer::EditorServer(LocalEngine& engine) : engine_(engine), token_(control::generateSessionToken()) {}

EditorServer::~EditorServer() { stop(); }

std::string EditorServer::start() {
    if (running()) return {};
    server_ = std::make_unique<cli::WsServer>("127.0.0.1", 0, token_);
    if (std::string error = server_->start(); !error.empty()) {
        server_.reset();
        return error;
    }
    port_ = server_->port();
    engine_.setListener([this](const std::vector<std::string>& messages) {
        std::lock_guard lock(outboxMutex_);
        outbox_.insert(outbox_.end(), messages.begin(), messages.end());
    });
    stop_ = false;
    thread_ = std::thread([this] { run(); });
    return {};
}

void EditorServer::stop() {
    engine_.setListener(nullptr);
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    if (server_) server_->stop();
    server_.reset();
    clients_.clear();
    port_ = 0;
}

void EditorServer::run() {
    const auto started = std::chrono::steady_clock::now();
    auto nextTelemetry = started;
    while (!stop_) {
        std::this_thread::sleep_for(kPollInterval);
        // This thread lives in the DAW's process: an exception escaping it would end the DAW.
        try {
            step(started, nextTelemetry);
        } catch (const std::exception& e) {
            std::cerr << "hephaestus: editor server: " << e.what() << "\n";
        }
    }
}

void EditorServer::step(std::chrono::steady_clock::time_point started,
                        std::chrono::steady_clock::time_point& nextTelemetry) {
    for (const auto& event : server_->drain()) onEvent(event);
    std::vector<std::string> pending;
    {
        std::lock_guard lock(outboxMutex_);
        pending.swap(outbox_);
    }
    for (const auto& m : pending) broadcast(m);
    const auto now = std::chrono::steady_clock::now();
    if (now < nextTelemetry) return;
    nextTelemetry = now + kTelemetryInterval;
    const double ms = std::chrono::duration<double, std::milli>(now - started).count();
    broadcast(engine_.telemetry(ms), false); // skipped for clients that fall behind
}

void EditorServer::onEvent(const cli::WsServer::Event& e) {
    prune();
    switch (e.kind) {
    case cli::WsServer::Event::Kind::Open:
        clients_.push_back(e.client);
        for (const auto& m : engine_.welcome()) cli::WsServer::send(e.client, m);
        break;
    case cli::WsServer::Event::Kind::Message: {
        const bool known = std::any_of(clients_.begin(), clients_.end(), [&](const auto& k) {
            return !k.owner_before(e.client) && !e.client.owner_before(k);
        });
        if (!known) return; // its origin or token was rejected
        const auto out = engine_.handle(e.text);
        for (const auto& m : out.reply) cli::WsServer::send(e.client, m);
        for (const auto& m : out.broadcast) broadcast(m);
        break;
    }
    case cli::WsServer::Event::Kind::Close: break; // pruned once expired
    }
}

void EditorServer::broadcast(const std::string& message, bool essential) {
    for (const auto& c : clients_) cli::WsServer::send(c, message, essential);
}

void EditorServer::prune() {
    clients_.erase(std::remove_if(clients_.begin(), clients_.end(), [](const auto& c) { return c.expired(); }),
                   clients_.end());
}

} // namespace hep::plugin
