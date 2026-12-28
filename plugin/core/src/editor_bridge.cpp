#include "hep/plugin/editor_bridge.hpp"

#include <iostream>
#include <utility>

namespace hep::plugin {
namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(10);
constexpr auto kTelemetryInterval = std::chrono::milliseconds(66); // ~15 Hz, as dsp-cli serve
constexpr std::size_t kMaxPendingRequests = 4096;                  // a page flooding a stalled bridge

} // namespace

EditorBridge::EditorBridge(LocalEngine& engine, Deliver deliver) : engine_(engine), deliver_(std::move(deliver)) {}

EditorBridge::~EditorBridge() { stop(); }

void EditorBridge::start() {
    if (thread_.joinable()) return;
    engine_.setListener([this](const std::vector<std::string>& messages) {
        std::lock_guard lock(inboxMutex_);
        reports_.insert(reports_.end(), messages.begin(), messages.end());
    });
    stop_ = false;
    thread_ = std::thread([this] { run(); });
}

void EditorBridge::stop() {
    engine_.setListener(nullptr);
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void EditorBridge::open() {
    std::lock_guard lock(inboxMutex_);
    openPending_ = true;
    requests_.clear(); // those of the page that went away
}

void EditorBridge::receive(std::string message) {
    std::lock_guard lock(inboxMutex_);
    if (requests_.size() < kMaxPendingRequests) requests_.push_back(std::move(message));
}

void EditorBridge::run() {
    const auto started = std::chrono::steady_clock::now();
    auto nextTelemetry = started;
    while (!stop_) {
        std::this_thread::sleep_for(kPollInterval);
        // This thread lives in the DAW's process: an exception escaping it would end the DAW.
        try {
            step(started, nextTelemetry);
        } catch (const std::exception& e) {
            std::cerr << "hephaestus: editor bridge: " << e.what() << "\n";
        }
    }
}

void EditorBridge::step(std::chrono::steady_clock::time_point started,
                        std::chrono::steady_clock::time_point& nextTelemetry) {
    bool open = false;
    std::vector<std::string> requests;
    std::vector<std::string> reports;
    {
        std::lock_guard lock(inboxMutex_);
        std::swap(open, openPending_);
        requests.swap(requests_);
        reports.swap(reports_);
    }
    std::vector<std::string> out;
    if (open) {
        opened_ = true;
        out = engine_.welcome();
    }
    if (!opened_) return; // nobody to tell yet
    out.insert(out.end(), std::make_move_iterator(reports.begin()), std::make_move_iterator(reports.end()));
    for (const auto& request : requests) {
        auto result = engine_.handle(request);
        out.insert(out.end(), std::make_move_iterator(result.reply.begin()), std::make_move_iterator(result.reply.end()));
        out.insert(out.end(), std::make_move_iterator(result.broadcast.begin()),
                   std::make_move_iterator(result.broadcast.end()));
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= nextTelemetry) {
        nextTelemetry = now + kTelemetryInterval;
        out.push_back(engine_.telemetry(std::chrono::duration<double, std::milli>(now - started).count()));
    }
    if (!out.empty()) deliver_(std::move(out));
}

} // namespace hep::plugin
