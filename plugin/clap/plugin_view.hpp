#pragma once

// The plugin window's content: the editor page in a native WebView (choc), placed
// inside the window the host gives us (an NSView on macOS, an HWND on Windows).
// The page talks to the engine through the window itself, not a socket (a
// sandboxed host refuses those): a WebSocket stand-in the view installs carries
// the protocol messages to `onMessage` and back through deliver().

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace choc::ui {
class WebView;
}

namespace hep::plugin {

class PluginView {
public:
    struct Link {
        std::function<void()> onOpen;                   // the page (re)connected
        std::function<void(std::string)> onMessage;     // a protocol message from the page
        std::function<void(std::string)> onLog;         // a script error or console.error of the page
    };
    // ui: the folder with the page's files. The link's functions run on the main thread.
    PluginView(const std::filesystem::path& ui, Link link);
    ~PluginView(); // leaves the host window first
    PluginView(const PluginView&) = delete;
    PluginView& operator=(const PluginView&) = delete;

    bool attach(void* parent, std::uint32_t width, std::uint32_t height);
    void setSize(std::uint32_t width, std::uint32_t height);
    void setVisible(bool visible);
    bool valid() const noexcept { return child_ != nullptr; } // false when the system gave no web view
    void* nativeView() const noexcept { return child_; }      // for a development window
    // Main thread: runs `script` in the page; `done` gets its result as JSON, or the error.
    void evaluate(const std::string& script, std::function<void(const std::string& error, const std::string& json)> done);
    // Any thread: messages for the page, handed over on the main thread (dropped once the view is gone).
    void deliver(std::vector<std::string> messages);

private:
    struct Shared; // what a posted delivery may still reach after the view is gone
    std::shared_ptr<Shared> shared_;
    std::unique_ptr<choc::ui::WebView> web_;
    void* child_ = nullptr;
    bool attached_ = false;
};

// Native glue (plugin_view_mac.mm, plugin_view_win.cpp).
namespace native {
void attachChild(void* parent, void* child, std::uint32_t width, std::uint32_t height);
void resizeChild(void* child, std::uint32_t width, std::uint32_t height);
void showChild(void* child, bool visible);
void detachChild(void* child);
} // namespace native

} // namespace hep::plugin
