// The macOS menu bar: the app menu (About, Hide, Quit with Cmd-Q) and an Edit
// menu, without which Cmd-C / Cmd-V / Cmd-A do nothing in the editor's text fields.

#include "app_menu.hpp"

#import <Cocoa/Cocoa.h>

namespace hep::desktop {

namespace {

NSMenuItem* item(NSString* title, SEL action, NSString* key) {
    return [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key];
}

} // namespace

void installMenuBar() {
    NSMenu* bar = [[NSMenu alloc] init];

    NSMenuItem* appItem = [[NSMenuItem alloc] init];
    NSMenu* appMenu = [[NSMenu alloc] initWithTitle:@"Hephaestus"];
    [appMenu addItem:item(@"About Hephaestus", @selector(orderFrontStandardAboutPanel:), @"")];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItem:item(@"Hide Hephaestus", @selector(hide:), @"h")];
    NSMenuItem* hideOthers = item(@"Hide Others", @selector(hideOtherApplications:), @"h");
    [hideOthers setKeyEquivalentModifierMask:NSEventModifierFlagCommand | NSEventModifierFlagOption];
    [appMenu addItem:hideOthers];
    [appMenu addItem:item(@"Show All", @selector(unhideAllApplications:), @"")];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItem:item(@"Quit Hephaestus", @selector(terminate:), @"q")];
    [appItem setSubmenu:appMenu];
    [bar addItem:appItem];

    NSMenuItem* editItem = [[NSMenuItem alloc] initWithTitle:@"Edit" action:nil keyEquivalent:@""];
    NSMenu* editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
    [editMenu addItem:item(@"Undo", @selector(undo:), @"z")];
    NSMenuItem* redo = item(@"Redo", @selector(redo:), @"z");
    [redo setKeyEquivalentModifierMask:NSEventModifierFlagCommand | NSEventModifierFlagShift];
    [editMenu addItem:redo];
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItem:item(@"Cut", @selector(cut:), @"x")];
    [editMenu addItem:item(@"Copy", @selector(copy:), @"c")];
    [editMenu addItem:item(@"Paste", @selector(paste:), @"v")];
    [editMenu addItem:item(@"Select All", @selector(selectAll:), @"a")];
    [editItem setSubmenu:editMenu];
    [bar addItem:editItem];

    NSMenuItem* windowItem = [[NSMenuItem alloc] initWithTitle:@"Window" action:nil keyEquivalent:@""];
    NSMenu* windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];
    [windowMenu addItem:item(@"Minimize", @selector(performMiniaturize:), @"m")];
    [windowMenu addItem:item(@"Zoom", @selector(performZoom:), @"")];
    [windowItem setSubmenu:windowMenu];
    [bar addItem:windowItem];
    [NSApp setWindowsMenu:windowMenu];

    [NSApp setMainMenu:bar];
}

} // namespace hep::desktop
