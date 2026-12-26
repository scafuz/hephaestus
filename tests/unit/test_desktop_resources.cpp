#include "desktop_resources.hpp"

#include <gtest/gtest.h>

#include <filesystem>

using namespace hep::desktop;
namespace fs = std::filesystem;

TEST(DesktopResources, PagePathsMapInsideTheUiFolder) {
    const fs::path root = "/app/Resources/ui";
    EXPECT_EQ(resourceFile(root, "/editor/index.html"), root / "editor/index.html");
    EXPECT_EQ(resourceFile(root, "/editor/js/app.js?v=2"), root / "editor/js/app.js") << "query dropped";
    EXPECT_EQ(resourceFile(root, "/lib/a%20b.js"), root / "lib/a b.js") << "percent-decoded";
}

TEST(DesktopResources, NothingOutsideTheUiFolderIsServed) {
    const fs::path root = "/app/Resources/ui";
    for (const char* bad : {"/../secret", "/editor/../../x", "/%2e%2e/x", "/editor/..%2fx", "//etc/passwd", "", "/",
                            "/editor/\\..\\x", "/a%00b"}) {
        EXPECT_FALSE(resourceFile(root, bad).has_value()) << bad;
    }
}

TEST(DesktopResources, MimeTypesForTheEditorFiles) {
    EXPECT_EQ(mimeType("index.html"), "text/html");
    EXPECT_EQ(mimeType("app.js"), "text/javascript");
    EXPECT_EQ(mimeType("editor.css"), "text/css");
    EXPECT_EQ(mimeType("logo.svg"), "image/svg+xml");
    EXPECT_EQ(mimeType("shot.PNG"), "image/png");
    EXPECT_EQ(mimeType("data.json"), "application/json");
    EXPECT_EQ(mimeType("font.woff2"), "font/woff2");
    EXPECT_EQ(mimeType("unknown.bin"), "application/octet-stream");
}

TEST(DesktopResources, StartPageOpensTheEditionsPageWithAddressAndToken) {
    const std::string html = startPage(51234, "ab12", editionInfo(Edition::Rig).page);
    EXPECT_NE(html.find("/editor/index.html?ws=127.0.0.1:51234&token=ab12"), std::string::npos) << html;
    EXPECT_NE(html.find("<!DOCTYPE html>"), std::string::npos);
    EXPECT_NE(startPage(1, "t", editionInfo(Edition::Live).page).find("/live/index.html?ws="), std::string::npos);
}

TEST(DesktopResources, TheTwoEditionsNeverShareTheirFiles) {
    const auto rig = editionInfo(Edition::Rig);
    const auto live = editionInfo(Edition::Live);
    EXPECT_STRNE(rig.windowTitle, live.windowTitle);
    EXPECT_STRNE(rig.libraryDir, live.libraryDir);
    EXPECT_STRNE(rig.midiFile, live.midiFile);
    EXPECT_STRNE(rig.audioFile, live.audioFile);
    EXPECT_STRNE(rig.startGraph, live.startGraph);
}
