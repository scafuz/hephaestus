// The plugin window (CLAP gui extension): embedded only, resizable, the editor page.

#include "hep/plugin/editor_bridge.hpp"
#include "hep_plugin.hpp"
#include "plugin_log.hpp"
#include "plugin_view.hpp"

#include <algorithm>
#include <cstring>
#include <iostream>

namespace hep::plugin {
namespace {

constexpr std::uint32_t kMinWidth = 960;
constexpr std::uint32_t kMinHeight = 620;
constexpr std::uint32_t kMaxSize = 8192;

#if defined(__APPLE__)
constexpr const char* kWindowApi = CLAP_WINDOW_API_COCOA;
#elif defined(_WIN32)
constexpr const char* kWindowApi = CLAP_WINDOW_API_WIN32;
#else
constexpr const char* kWindowApi = "";
#endif

HepPlugin* self(const clap_plugin_t* p) { return static_cast<HepPlugin*>(p->plugin_data); }

// Nothing may throw into the host (threads, sockets and the web view can fail here).
template <typename F>
bool guarded(F&& f) noexcept {
    try {
        return f();
    } catch (const std::exception& e) {
        std::cerr << "hephaestus: editor window: " << e.what() << "\n";
    } catch (...) {
        std::cerr << "hephaestus: editor window failed\n";
    }
    return false;
}

void* nativeHandle(const clap_window_t* window) {
#if defined(__APPLE__)
    return window->cocoa;
#elif defined(_WIN32)
    return window->win32;
#else
    (void)window;
    return nullptr;
#endif
}

} // namespace

bool HepPlugin::guiCreate() {
    if (view_) return true;
    // The page and the engine meet through the window (a sandboxed host refuses sockets).
    PluginView::Link link;
    link.onMessage = [this](std::string message) { if (bridge_) bridge_->receive(std::move(message)); };
    link.onOpen = [this] {
        logLine("the editor page is connected");
        if (bridge_) bridge_->open();
    };
    link.onLog = [](const std::string& text) { logLine("page: " + text); };
    logLine("opening the editor window, pages in " + (resources_ / "ui").string());
    view_ = std::make_unique<PluginView>(resources_ / "ui", std::move(link));
    if (!view_->valid()) {
        std::cerr << "hephaestus: the system could not create the editor's web view\n";
        guiDestroy();
        return false;
    }
    bridge_ = std::make_unique<EditorBridge>(*engine_, [view = view_.get()](std::vector<std::string> messages) {
        view->deliver(std::move(messages)); // the bridge stops before the view goes
    });
    bridge_->start();
    return true;
}

void HepPlugin::guiDestroy() {
    bridge_.reset(); // stops delivering first, then the page goes
    view_.reset();
}

bool HepPlugin::guiSetParent(const clap_window_t* window) {
    if (!view_ || window == nullptr || std::strcmp(window->api, kWindowApi) != 0) return false;
    return view_->attach(nativeHandle(window), guiWidth_, guiHeight_);
}

bool HepPlugin::guiSetSize(std::uint32_t width, std::uint32_t height) {
    guiWidth_ = std::clamp(width, kMinWidth, kMaxSize);
    guiHeight_ = std::clamp(height, kMinHeight, kMaxSize);
    if (view_) view_->setSize(guiWidth_, guiHeight_);
    return true;
}

bool HepPlugin::guiShow(bool visible) {
    if (!view_) return false;
    view_->setVisible(visible);
    return true;
}

const void* HepPlugin::guiExtension() {
    static const clap_plugin_gui_t gui = {
        [](const clap_plugin_t*, const char* api, bool floating) { return !floating && std::strcmp(api, kWindowApi) == 0; },
        [](const clap_plugin_t*, const char** api, bool* floating) {
            *api = kWindowApi;
            *floating = false;
            return true;
        },
        [](const clap_plugin_t* p, const char* api, bool floating) {
            if (floating || std::strcmp(api, kWindowApi) != 0) return false;
            const bool ok = guarded([&] { return self(p)->guiCreate(); });
            if (!ok) self(p)->guiDestroy();
            return ok;
        },
        [](const clap_plugin_t* p) { self(p)->guiDestroy(); },
        [](const clap_plugin_t*, double) { return false; }, // sizes are in logical pixels on macOS
        [](const clap_plugin_t* p, std::uint32_t* w, std::uint32_t* h) {
            *w = self(p)->guiWidth_;
            *h = self(p)->guiHeight_;
            return true;
        },
        [](const clap_plugin_t*) { return true; },
        [](const clap_plugin_t*, clap_gui_resize_hints_t* hints) {
            hints->can_resize_horizontally = true;
            hints->can_resize_vertically = true;
            hints->preserve_aspect_ratio = false;
            return true;
        },
        [](const clap_plugin_t*, std::uint32_t* w, std::uint32_t* h) {
            *w = std::clamp(*w, kMinWidth, kMaxSize);
            *h = std::clamp(*h, kMinHeight, kMaxSize);
            return true;
        },
        [](const clap_plugin_t* p, std::uint32_t w, std::uint32_t h) { return self(p)->guiSetSize(w, h); },
        [](const clap_plugin_t* p, const clap_window_t* window) {
            return guarded([&] { return self(p)->guiSetParent(window); });
        },
        [](const clap_plugin_t*, const clap_window_t*) { return false; }, // embedded only
        [](const clap_plugin_t*, const char*) {},
        [](const clap_plugin_t* p) { return self(p)->guiShow(true); },
        [](const clap_plugin_t* p) { return self(p)->guiShow(false); },
    };
    return &gui;
}

} // namespace hep::plugin
