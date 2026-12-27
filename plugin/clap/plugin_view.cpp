#include "plugin_view.hpp"

#include "desktop_resources.hpp"
#include "hep/control/protocol.hpp"

#include "choc/gui/choc_WebView.h"

#include <fstream>
#include <iterator>

namespace hep::plugin {
namespace {

constexpr const char* kEditorPage = "editor/index.html";

std::string readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The same page origin as the desktop apps: the server already trusts it.
choc::ui::WebView::Options options(const std::filesystem::path& ui, int port, const std::string& token) {
    choc::ui::WebView::Options o;
#if defined(_WIN32)
    o.customSchemeURI = std::string(control::kAppOriginWindows) + "/";
#else
    o.customSchemeURI = std::string(control::kAppOriginMac) + "/";
#endif
    o.acceptsFirstMouseClick = true;
    o.fetchResource = [ui, port, token](const std::string& path) -> std::optional<choc::ui::WebView::Options::Resource> {
        if (path == "/" || path.empty()) {
            return choc::ui::WebView::Options::Resource(desktop::startPage(port, token, kEditorPage), "text/html");
        }
        const auto file = desktop::resourceFile(ui, path);
        if (!file || !std::filesystem::is_regular_file(*file)) return std::nullopt;
        return choc::ui::WebView::Options::Resource(readFile(*file), desktop::mimeType(*file));
    };
    return o;
}

} // namespace

PluginView::PluginView(const std::filesystem::path& ui, int port, const std::string& token)
    : web_(std::make_unique<choc::ui::WebView>(options(ui, port, token))), child_(web_->getViewHandle()) {}

PluginView::~PluginView() {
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
