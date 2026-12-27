// macOS glue: the WebView's NSView inside the host's NSView, filling it.

#include "plugin_view.hpp"

#import <AppKit/AppKit.h>

namespace hep::plugin::native {

void attachChild(void* parent, void* child, std::uint32_t width, std::uint32_t height) {
    NSView* host = static_cast<NSView*>(parent);
    NSView* view = static_cast<NSView*>(child);
    [view setFrame:NSMakeRect(0, 0, width, height)];
    [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [host addSubview:view];
}

void resizeChild(void* child, std::uint32_t width, std::uint32_t height) {
    [static_cast<NSView*>(child) setFrameSize:NSMakeSize(width, height)];
}

void showChild(void* child, bool visible) { [static_cast<NSView*>(child) setHidden:!visible]; }

void detachChild(void* child) { [static_cast<NSView*>(child) removeFromSuperview]; }

} // namespace hep::plugin::native
