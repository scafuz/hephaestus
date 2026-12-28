#include "plugin_view.hpp"

#include "desktop_resources.hpp"
#include "plugin_edition.hpp"
#include "plugin_log.hpp"
#include "hep/control/protocol.hpp"

#include "choc/gui/choc_MessageLoop.h"
#include "choc/text/choc_JSON.h"
#include "choc/gui/choc_WebView.h"

#include <fstream>
#include <iterator>

namespace hep::plugin {
namespace {

std::string readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The page's WebSocket to the engine, replaced by the window's own link: a page
// asking for ws://127.0.0.1:0/ (the start page's address) gets this stand-in.
// hepBridgeOpen/hepBridgeSend are bound below; deliver() calls __hepBridge.deliver.
constexpr const char* kBridgeScript = R"JS((function () {
  'use strict';
  const Native = window.WebSocket;
  const bridge = { socket: null };
  function BridgeSocket(url) {
    this.url = url; this.readyState = 0; this.onopen = null; this.onmessage = null; this.onclose = null; this.onerror = null;
    bridge.socket = this;
    setTimeout(() => window.hepBridgeOpen(), 0);
  }
  BridgeSocket.prototype.send = function (text) { if (this.readyState === 1) window.hepBridgeSend(String(text)); };
  BridgeSocket.prototype.close = function () { this.readyState = 3; if (bridge.socket === this) bridge.socket = null; };
  bridge.deliver = function (messages) {
    const s = bridge.socket;
    if (!s) return;
    if (s.readyState === 0) { s.readyState = 1; if (s.onopen) s.onopen({}); }
    for (const m of messages) if (s.onmessage) s.onmessage({ data: JSON.stringify(m) });
  };
  function WebSocket(url, protocols) {
    return /^ws:\/\/127\.0\.0\.1:0\//.test(String(url)) ? new BridgeSocket(url) : new Native(url, protocols);
  }
  Object.assign(WebSocket, { CONNECTING: 0, OPEN: 1, CLOSING: 2, CLOSED: 3 });
  window.WebSocket = WebSocket;
  window.__hepBridge = bridge;
  // Script errors go to the host's log: a plugin window has no console to look at.
  const report = (text) => { try { window.hepBridgeLog(String(text).slice(0, 2000)); } catch (e) { /* no binding */ } };
  window.addEventListener('error', (e) => report((e.message || 'error') + ' @ ' + (e.filename || '') + ':' + (e.lineno || 0)));
  window.addEventListener('unhandledrejection', (e) => report('unhandled: ' + (e.reason && (e.reason.message || JSON.stringify(e.reason)))));
  const consoleError = console.error.bind(console);
  console.error = (...a) => { report(a.map(String).join(' ')); consoleError(...a); };
})();)JS";

// The same page origin as the desktop apps.
std::string origin() {
#if defined(_WIN32)
    return std::string(control::kAppOriginWindows) + "/";
#else
    return std::string(control::kAppOriginMac) + "/";
#endif
}

choc::ui::WebView::Options options(const std::filesystem::path& ui) {
    choc::ui::WebView::Options o;
    o.customSchemeURI = origin();
    o.acceptsFirstMouseClick = true;
    o.fetchResource = [ui](const std::string& path) -> std::optional<choc::ui::WebView::Options::Resource> {
        if (path == "/" || path.empty()) {
            // Port 0: the bridge's address (kBridgeScript), no socket and no token.
            return choc::ui::WebView::Options::Resource(desktop::startPage(0, "bridge", desktop::editionInfo(kEdition).page),
                                                        "text/html");
        }
        const auto file = desktop::resourceFile(ui, path);
        std::error_code ec;
        if (!file || !std::filesystem::is_regular_file(*file, ec)) {
            logLine("the page asked for a missing file: " + path + (ec ? " (" + ec.message() + ")" : ""));
            return std::nullopt;
        }
        return choc::ui::WebView::Options::Resource(readFile(*file), desktop::mimeType(*file));
    };
    return o;
}

} // namespace

struct PluginView::Shared {
    choc::ui::WebView* web = nullptr; // main thread only; null once the view is gone
};

PluginView::PluginView(const std::filesystem::path& ui, Link link)
    : shared_(std::make_shared<Shared>()), web_(std::make_unique<choc::ui::WebView>(options(ui))),
      child_(web_->getViewHandle()) {
    shared_->web = web_.get();
    web_->addInitScript(kBridgeScript);
    web_->bind("hepBridgeOpen", [onOpen = std::move(link.onOpen)](const choc::value::ValueView&) {
        if (onOpen) onOpen();
        return choc::value::Value();
    });
    web_->bind("hepBridgeSend", [onMessage = std::move(link.onMessage)](const choc::value::ValueView& args) {
        if (onMessage && args.isArray() && args.size() > 0 && args[0].isString()) onMessage(std::string(args[0].getString()));
        return choc::value::Value();
    });
    web_->bind("hepBridgeLog", [onLog = std::move(link.onLog)](const choc::value::ValueView& args) {
        if (onLog && args.isArray() && args.size() > 0 && args[0].isString()) onLog(std::string(args[0].getString()));
        return choc::value::Value();
    });
    // Straight to the page (no redirecting start page): port 0 is the bridge's address (kBridgeScript).
    web_->navigate(origin() + desktop::editionInfo(kEdition).page +
                   "?ws=127.0.0.1:0&token=bridge");
}

void PluginView::evaluate(const std::string& script, std::function<void(const std::string&, const std::string&)> done) {
    web_->evaluateJavascript(script, [done = std::move(done)](const std::string& error, const choc::value::ValueView& value) {
        if (done) done(error, choc::json::toString(value));
    });
}

void PluginView::deliver(std::vector<std::string> messages) {
    if (messages.empty()) return;
    // JSON is JavaScript: the messages, as they are, make the array literal.
    std::string script = "window.__hepBridge&&window.__hepBridge.deliver([";
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (i > 0) script += ',';
        script += messages[i];
    }
    script += "])";
    choc::messageloop::postMessage([weak = std::weak_ptr<Shared>(shared_), script = std::move(script)] {
        if (const auto shared = weak.lock(); shared && shared->web != nullptr) shared->web->evaluateJavascript(script);
    });
}

PluginView::~PluginView() {
    shared_->web = nullptr; // deliveries still queued on the main thread now do nothing
    if (attached_ && child_ != nullptr) native::detachChild(child_);
}

bool PluginView::attach(void* parent, std::uint32_t width, std::uint32_t height) {
    if (parent == nullptr || child_ == nullptr) return false;
    native::attachChild(parent, child_, width, height);
    attached_ = true;
    return true;
}

void PluginView::setSize(std::uint32_t width, std::uint32_t height) {
    if (attached_) native::resizeChild(child_, width, height);
}

void PluginView::setVisible(bool visible) {
    if (attached_) native::showChild(child_, visible);
}

} // namespace hep::plugin
