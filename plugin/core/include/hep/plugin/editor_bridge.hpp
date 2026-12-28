#pragma once

// The plugin window's in-process link to its engine. A sandboxed host (GarageBand
// and Logic run AUs out of process, in a sandbox that refuses inbound sockets)
// does not let the page reach a loopback WebSocket, so the window carries the
// same protocol messages itself: the page posts requests (receive), the bridge
// delivers replies, broadcasts and telemetry in batches (Deliver). One page.
//
// Its thread is the only one that calls the engine's protocol side and Deliver:
// requests, telemetry at ~15 Hz, and what the engine reports by itself (a loaded
// state, a new sample rate), which arrives through LocalEngine's listener.

#include "hep/plugin/local_engine.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hep::plugin {

class EditorBridge {
public:
    // Called on the bridge's thread with the messages for the page, in order.
    using Deliver = std::function<void(std::vector<std::string>)>;

    EditorBridge(LocalEngine& engine, Deliver deliver);
    ~EditorBridge(); // stops
    EditorBridge(const EditorBridge&) = delete;
    EditorBridge& operator=(const EditorBridge&) = delete;

    void start();
    void stop();
    // Any thread. The page is (re)loaded: it gets the welcome sequence, then everything else.
    void open();
    // Any thread: a protocol message from the page. Dropped until the page has opened.
    void receive(std::string message);

private:
    void run();
    void step(std::chrono::steady_clock::time_point started, std::chrono::steady_clock::time_point& nextTelemetry);

    LocalEngine& engine_;
    Deliver deliver_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    bool opened_ = false; // bridge thread only

    std::mutex inboxMutex_; // page and engine listener → bridge thread
    bool openPending_ = false;
    std::vector<std::string> requests_;
    std::vector<std::string> reports_;
};

} // namespace hep::plugin
