// Windows glue: the WebView's window as a child of the host's window.

#include "plugin_view.hpp"

#include <windows.h>

namespace hep::plugin::native {

void attachChild(void* parent, void* child, std::uint32_t width, std::uint32_t height) {
    const auto hwnd = static_cast<HWND>(child);
    SetWindowLongPtrW(hwnd, GWL_STYLE, WS_CHILD | WS_VISIBLE);
    SetParent(hwnd, static_cast<HWND>(parent));
    SetWindowPos(hwnd, nullptr, 0, 0, static_cast<int>(width), static_cast<int>(height), SWP_NOZORDER | SWP_FRAMECHANGED);
}

void resizeChild(void* child, std::uint32_t width, std::uint32_t height) {
    SetWindowPos(static_cast<HWND>(child), nullptr, 0, 0, static_cast<int>(width), static_cast<int>(height),
                 SWP_NOZORDER | SWP_NOMOVE);
}

void showChild(void* child, bool visible) { ShowWindow(static_cast<HWND>(child), visible ? SW_SHOW : SW_HIDE); }

void detachChild(void* child) { SetParent(static_cast<HWND>(child), nullptr); }

} // namespace hep::plugin::native
