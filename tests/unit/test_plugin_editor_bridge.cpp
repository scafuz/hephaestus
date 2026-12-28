// The plugin window's in-process link to its engine: what a sandboxed host
// (GarageBand, Logic: AUs out of process) allows when it refuses sockets.

#include "hep/plugin/editor_bridge.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using namespace hep::plugin;
using json = nlohmann::json;

namespace {

const char* kGraph = R"({
  "version": 1, "io": { "inputs": 1, "outputs": 2 },
  "nodes": [ { "id": "g1", "type": "hep.gain" } ],
  "connections": [ { "from": "in:0", "to": "g1:0" }, { "from": "g1:0", "to": "out:0" }, { "from": "g1:0", "to": "out:1" } ]
})";

// Collects what the bridge delivers to the page.
class Page {
public:
    EditorBridge::Deliver deliver() {
        return [this](std::vector<std::string> batch) {
            std::lock_guard lock(mutex_);
            for (auto& m : batch) inbox_.push_back(json::parse(m));
            cv_.notify_all();
        };
    }
    std::optional<json> next(const std::string& type, std::chrono::milliseconds wait = std::chrono::seconds(5)) {
        std::unique_lock lock(mutex_);
        const auto deadline = std::chrono::steady_clock::now() + wait;
        while (true) {
            for (auto it = inbox_.begin(); it != inbox_.end(); ++it) {
                if ((*it)["type"] == type) {
                    json found = *it;
                    inbox_.erase(inbox_.begin(), it + 1);
                    return found;
                }
            }
            if (cv_.wait_until(lock, deadline) == std::cv_status::timeout) return std::nullopt;
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<json> inbox_;
};


} // namespace

TEST(PluginEditorBridge, APageThatOpensGetsTheWelcomeThenTelemetry) {
    LocalEngineOptions options;
    options.initialGraphJson = kGraph;
    LocalEngine engine(options);
    Page page;
    EditorBridge bridge(engine, page.deliver());
    bridge.start();
    bridge.open();
    EXPECT_TRUE(page.next("hello").has_value());
    EXPECT_TRUE(page.next("graph").has_value());
    EXPECT_TRUE(page.next("telemetry").has_value());
}

TEST(PluginEditorBridge, RequestsGetTheirReplyAndChangesReachThePage) {
    LocalEngineOptions options;
    options.initialGraphJson = kGraph;
    LocalEngine engine(options);
    Page page;
    EditorBridge bridge(engine, page.deliver());
    bridge.start();
    bridge.open();
    ASSERT_TRUE(page.next("graph").has_value());
    bridge.receive(R"({"type":"param.set","id":7,"node":"g1","param":"gain_db","value":-6})");
    const auto ack = page.next("ack");
    ASSERT_TRUE(ack.has_value());
    EXPECT_EQ((*ack)["id"], 7);
    bridge.receive(R"({"type":"ping","id":8})");
    EXPECT_TRUE(page.next("pong").has_value());
}

TEST(PluginEditorBridge, NothingIsDeliveredBeforeThePageOpensOrAfterStop) {
    LocalEngineOptions options;
    options.initialGraphJson = kGraph;
    LocalEngine engine(options);
    Page page;
    {
        EditorBridge bridge(engine, page.deliver());
        bridge.start();
        bridge.receive(R"({"type":"ping","id":1})"); // the page is not there yet: dropped
        bridge.stop();
        bridge.stop(); // twice is fine
    }
    EXPECT_FALSE(page.next("pong", std::chrono::milliseconds(300)).has_value());
}
