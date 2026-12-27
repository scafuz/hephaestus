// dsp-cli serve --lan over a real socket (loopback): the UI files over HTTP on
// the WebSocket's port, pairing, paired clients, refused strangers.

#include "lan_gate.hpp"
#include "ws_server.hpp"

#include <gtest/gtest.h>
#include <ixwebsocket/IXHttpClient.h>
#include <ixwebsocket/IXWebSocket.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <regex>
#include <thread>

using namespace hep::cli;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

class Peer {
public:
    Peer(const std::string& url, const std::string& origin = {}) {
        ws_.setUrl(url);
        ws_.disableAutomaticReconnection();
        if (origin.empty()) {
            ws_.setDisabledDefaultHeaders({"Origin"});
        } else {
            ws_.setExtraHeaders({{"Origin", origin}});
        }
        ws_.setOnMessageCallback([this](const ix::WebSocketMessagePtr& m) {
            std::lock_guard lock(mutex_);
            if (m->type == ix::WebSocketMessageType::Open) open_ = true;
            if (m->type == ix::WebSocketMessageType::Message) inbox_.push_back(json::parse(m->str));
            if (m->type == ix::WebSocketMessageType::Close) closed_ = true;
            cv_.notify_all();
        });
        ws_.start();
    }
    ~Peer() { ws_.stop(); }
    bool waitOpen() {
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, std::chrono::seconds(5), [this] { return open_ || closed_; }) && open_ && !closed_;
    }
    bool waitClosed() {
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, std::chrono::seconds(5), [this] { return closed_; });
    }
    std::optional<json> request(const json& msg) {
        ws_.send(msg.dump());
        std::unique_lock lock(mutex_);
        if (!cv_.wait_for(lock, std::chrono::seconds(5), [this] { return !inbox_.empty() || closed_; }) || inbox_.empty()) {
            return std::nullopt;
        }
        json m = inbox_.front();
        inbox_.pop_front();
        return m;
    }

private:
    ix::WebSocket ws_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<json> inbox_;
    bool open_ = false;
    bool closed_ = false;
};

class LanServer : public ::testing::Test {
protected:
    void SetUp() override {
        root_ = fs::path(HEP_TEST_TMP_DIR) / "lan-server";
        fs::remove_all(root_);
        fs::create_directories(root_ / "ui" / "editor");
        std::ofstream(root_ / "ui" / "editor" / "index.html") << "<!DOCTYPE html><title>editor</title>";
        std::ofstream(root_ / "secret.txt") << "outside the UI";
        gate_ = std::make_unique<LanGate>(root_ / "ui", root_ / "clients.json");
        gate_->setAnnouncer([this](const std::string& line) {
            std::lock_guard lock(mutex_);
            announced_.push_back(line);
        });
        gate_->openPairing(std::chrono::minutes(5)); // as at start
        server_ = std::make_unique<WsServer>("127.0.0.1", 0, "session-token", gate_.get());
        ASSERT_EQ(server_->start(), "");
        base_ = "127.0.0.1:" + std::to_string(server_->port());
    }
    void TearDown() override { server_->stop(); }

    ix::HttpResponsePtr get(const std::string& path, const std::string& host = {}) {
        ix::HttpClient http;
        auto args = http.createRequest();
        args->followRedirects = false;
        if (!host.empty()) args->extraHeaders["Host"] = host;
        return http.get("http://" + base_ + path, args);
    }
    std::string origin() const { return "http://" + base_; } // the device's own page
    // Pairs a client the way the pairing page does: two short connections.
    std::string pairClient(const std::string& name) {
        {
            Peer asking("ws://" + base_ + "/?pair=1", origin());
            if (!asking.waitOpen()) return {};
            const auto r = asking.request({{"type", "pair.request"}, {"id", 1}, {"name", name}});
            if (!r || (*r)["type"] != "ack") return {};
        }
        Peer confirming("ws://" + base_ + "/?pair=1", origin());
        if (!confirming.waitOpen()) return {};
        const auto r = confirming.request({{"type", "pair.confirm"}, {"id", 2}, {"code", lastCode()}});
        return r && (*r)["type"] == "ack" ? (*r)["client"].get<std::string>() : std::string{};
    }
    std::string lastCode() {
        std::lock_guard lock(mutex_);
        std::smatch m;
        for (auto it = announced_.rbegin(); it != announced_.rend(); ++it) {
            if (std::regex_search(*it, m, std::regex("\\): (\\d{6})$"))) return m[1];
        }
        return {};
    }
    bool openedOneProtocolClient() {
        for (int i = 0; i < 100; ++i) {
            for (const auto& e : server_->drain()) {
                if (e.kind == WsServer::Event::Kind::Open) return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    }

    fs::path root_;
    std::unique_ptr<LanGate> gate_;
    std::unique_ptr<WsServer> server_;
    std::string base_;
    std::mutex mutex_;
    std::vector<std::string> announced_;
};

} // namespace

TEST_F(LanServer, ServesTheUiFilesAndNothingElse) {
    const auto page = get("/editor/index.html");
    ASSERT_EQ(page->statusCode, 200);
    EXPECT_NE(page->body.find("editor"), std::string::npos);
    EXPECT_EQ(page->headers["Content-Type"], "text/html; charset=utf-8");
    EXPECT_EQ(page->headers["X-Frame-Options"], "DENY");
    EXPECT_EQ(get("/editor/")->statusCode, 200);
    const auto home = get("/");
    EXPECT_EQ(home->statusCode, 302);
    EXPECT_EQ(home->headers["Location"], "/editor/");
    EXPECT_EQ(get("/../secret.txt")->statusCode, 404);
    EXPECT_EQ(get("/%2e%2e/secret.txt")->statusCode, 404);
    EXPECT_EQ(get("/nothing.js")->statusCode, 404);
    fs::create_directories(root_ / "ui" / "dev");
    std::ofstream(root_ / "ui" / "dev" / "index.html") << "<!DOCTYPE html>";
    EXPECT_EQ(get("/dev/index.html")->statusCode, 404); // the developer console stays local
    EXPECT_EQ(get("/favicon.ico")->statusCode, 204);
}

TEST_F(LanServer, PairingGivesAClientTokenThatOpensTheProtocol) {
    const std::string client = pairClient("Test phone");
    ASSERT_EQ(client.size(), 64u);
    EXPECT_FALSE(openedOneProtocolClient()); // pairing connections reach nothing else
    Peer paired("ws://" + base_ + "/?client=" + client, origin());
    ASSERT_TRUE(paired.waitOpen());
    EXPECT_TRUE(openedOneProtocolClient());
    std::lock_guard lock(mutex_);
    EXPECT_NE(announced_.back().find("127.0.0.1"), std::string::npos) << announced_.back(); // who asked
}

TEST_F(LanServer, APairingConnectionAnswersOnceThenCloses) {
    Peer pairing("ws://" + base_ + "/?pair=1", origin());
    ASSERT_TRUE(pairing.waitOpen());
    const auto first = pairing.request({{"type", "get"}, {"id", 3}, {"what", "graph"}});
    ASSERT_TRUE(first);
    EXPECT_EQ((*first)["type"], "error");
    EXPECT_TRUE(pairing.waitClosed());
}

TEST_F(LanServer, PairingOnlyFromTheDevicesOwnPages) {
    Peer native("ws://" + base_ + "/?pair=1"); // no Origin: a script, or a sandboxed page
    EXPECT_TRUE(native.waitClosed());
    Peer foreign("ws://" + base_ + "/?pair=1", "http://evil.example");
    EXPECT_TRUE(foreign.waitClosed());
}

TEST_F(LanServer, PairingNeedsTheOwnerToOpenIt) {
    LanGate closed(root_ / "ui", root_ / "closed.json");
    WsServer other("127.0.0.1", 0, "t", &closed);
    ASSERT_EQ(other.start(), "");
    const std::string address = "127.0.0.1:" + std::to_string(other.port());
    Peer pairing("ws://" + address + "/?pair=1", "http://" + address);
    ASSERT_TRUE(pairing.waitOpen());
    const auto r = pairing.request({{"type", "pair.request"}, {"id", 1}, {"name", "x"}});
    ASSERT_TRUE(r);
    EXPECT_EQ((*r)["code"], "closed");
    other.stop();
}

TEST_F(LanServer, ARevokedClientIsDisconnected) {
    const std::string client = pairClient("Phone");
    ASSERT_FALSE(client.empty());
    Peer paired("ws://" + base_ + "/?client=" + client, origin());
    ASSERT_TRUE(paired.waitOpen());
    bool changed = false;
    const auto out = gate_->device(R"({"type":"clients.list"})");
    const auto list = json::parse(out.reply.back());
    const std::string id = list["clients"][0]["id"];
    const auto revoke = gate_->device(json{{"type", "clients.revoke"}, {"client", id}}.dump());
    changed = revoke.listChanged;
    EXPECT_TRUE(changed);
    EXPECT_EQ(revoke.revoked, id);
    server_->closeClient(revoke.revoked);
    EXPECT_TRUE(paired.waitClosed());
    Peer again("ws://" + base_ + "/?client=" + client, origin());
    EXPECT_TRUE(again.waitClosed());
}

TEST_F(LanServer, AnUnknownHostNameIsRefused) {
    EXPECT_EQ(get("/editor/index.html", "evil.example:8787")->statusCode, 421); // DNS rebinding
    EXPECT_EQ(get("/editor/index.html", "hephaestus.local:8787")->statusCode, 200);
}

TEST_F(LanServer, StrangersAreRefused) {
    Peer noToken("ws://" + base_ + "/");
    EXPECT_TRUE(noToken.waitClosed());
    Peer wrongClient("ws://" + base_ + "/?client=0123456789abcdef");
    EXPECT_TRUE(wrongClient.waitClosed());
    Peer foreign("ws://" + base_ + "/?token=session-token", "http://evil.example");
    EXPECT_TRUE(foreign.waitClosed());
    EXPECT_FALSE(openedOneProtocolClient());
}

TEST_F(LanServer, TheSessionTokenStillWorks) {
    Peer local("ws://" + base_ + "/?token=session-token");
    ASSERT_TRUE(local.waitOpen());
    EXPECT_TRUE(openedOneProtocolClient());
}

TEST(LanGateMessages, DeviceMessagesAreRecognisedByTheirType) {
    EXPECT_TRUE(LanGate::isDeviceMessage(R"({"type":"clients.list"})"));
    EXPECT_TRUE(LanGate::isDeviceMessage(R"({"id":1, "type" : "pair.open"})"));
    EXPECT_FALSE(LanGate::isDeviceMessage(R"({"type":"graph.ui","ui":{"note":"clients.list"}})"));
}

TEST(LanQuery, Values) {
    EXPECT_EQ(queryValue("/?pair=1", "pair"), "1");
    EXPECT_EQ(queryValue("/?a=1&client=abc#x", "client"), "abc");
    EXPECT_EQ(queryValue("/?clientx=abc", "client"), std::nullopt);
    EXPECT_EQ(queryValue("/path", "pair"), std::nullopt);
}
