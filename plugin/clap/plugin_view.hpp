#pragma once

// The plugin window's content: the editor page in a native WebView (choc), placed
// inside the window the host gives us (an NSView on macOS, an HWND on Windows).

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace choc::ui {
class WebView;
}

namespace hep::plugin {

class PluginView {
public:
    // ui: the folder with the editor's files; port and token: the instance's editor server.
    PluginView(const std::filesystem::path& ui, int port, const std::string& token);
    ~PluginView(); // leaves the host window first
    PluginView(const PluginView&) = delete;
    PluginView& operator=(const PluginView&) = delete;

    bool attach(void* parent, std::uint32_t width, std::uint32_t height);
    void setSize(std::uint32_t width, std::uint32_t height);
    void setVisible(bool visible);
    bool valid() const noexcept { return child_ != nullptr; } // false when the system gave no web view

private:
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
