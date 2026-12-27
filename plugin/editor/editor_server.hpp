#pragma once

// The plugin window's link to its engine: the same loopback WebSocket and token
// as the desktop apps (ADR-0004), so the editor page runs unchanged. One server
// per plugin instance, running only while the window is open.
//
// Its control thread is the only one that talks to clients: protocol requests,
// telemetry at ~15 Hz, and what the engine reports by itself (a loaded state,
// a new sample rate), which arrives through LocalEngine's listener.

#include "hep/plugin/local_engine.hpp"
#include "ws_server.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hep::plugin {

class EditorServer {
public:
    explicit EditorServer(LocalEngine& engine);
    ~EditorServer(); // stops
    EditorServer(const EditorServer&) = delete;
    EditorServer& operator=(const EditorServer&) = delete;

    // Listens on 127.0.0.1, on a free port. Returns an error message, empty on success.
    std::string start();
    void stop();
    bool running() const noexcept { return thread_.joinable(); }
    int port() const noexcept { return port_; }
    const std::string& token() const noexcept { return token_; }

private:
    void run();
    void step(std::chrono::steady_clock::time_point started, std::chrono::steady_clock::time_point& nextTelemetry);
    void onEvent(const cli::WsServer::Event& event);
    void broadcast(const std::string& message, bool essential = true);
    void prune();

    LocalEngine& engine_;
    std::string token_;
    std::unique_ptr<cli::WsServer> server_;
    int port_ = 0;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::vector<cli::WsServer::Client> clients_; // control thread only

    std::mutex outboxMutex_; // engine listener → control thread
    std::vector<std::string> outbox_;
};

} // namespace hep::plugin
