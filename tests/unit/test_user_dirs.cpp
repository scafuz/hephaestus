#include "hep/control/user_dirs.hpp"

#include <gtest/gtest.h>

#include <map>
#include <string>

using namespace hep::control;
namespace fs = std::filesystem;

namespace {

EnvLookup env(std::map<std::string, std::string> vars) {
    return [vars = std::move(vars)](const char* name) -> fs::path {
        const auto it = vars.find(name);
        return it == vars.end() ? fs::path() : fs::path(it->second);
    };
}

} // namespace

TEST(UserDirs, MacUsesApplicationSupport) {
    const auto dirs = userDirectories(Platform::MacOS, env({{"HOME", "/Users/ann"}}));
    ASSERT_TRUE(dirs.has_value());
    EXPECT_EQ(dirs->data, fs::path("/Users/ann/Library/Application Support/Hephaestus"));
    EXPECT_EQ(dirs->config, dirs->data);
}

TEST(UserDirs, WindowsUsesRoamingAppData) {
    const auto dirs = userDirectories(Platform::Windows, env({{"APPDATA", "C:\\Users\\ann\\AppData\\Roaming"}}));
    ASSERT_TRUE(dirs.has_value());
    EXPECT_EQ(dirs->data, fs::path("C:\\Users\\ann\\AppData\\Roaming") / "Hephaestus");
    EXPECT_EQ(dirs->config, dirs->data);
}

TEST(UserDirs, WindowsFallsBackToTheUserProfile) {
    const auto dirs = userDirectories(Platform::Windows, env({{"USERPROFILE", "C:\\Users\\ann"}}));
    ASSERT_TRUE(dirs.has_value());
    EXPECT_EQ(dirs->data, fs::path("C:\\Users\\ann") / "AppData" / "Roaming" / "Hephaestus");
}

TEST(UserDirs, LinuxFollowsXdg) {
    const auto plain = userDirectories(Platform::Linux, env({{"HOME", "/home/ann"}}));
    ASSERT_TRUE(plain.has_value());
    EXPECT_EQ(plain->data, fs::path("/home/ann/.local/share/hephaestus"));
    EXPECT_EQ(plain->config, fs::path("/home/ann/.config/hephaestus"));

    const auto xdg = userDirectories(
        Platform::Linux, env({{"HOME", "/home/ann"}, {"XDG_DATA_HOME", "/data"}, {"XDG_CONFIG_HOME", "/cfg"}}));
    ASSERT_TRUE(xdg.has_value());
    EXPECT_EQ(xdg->data, fs::path("/data/hephaestus"));
    EXPECT_EQ(xdg->config, fs::path("/cfg/hephaestus"));
}

TEST(UserDirs, NoHomeMeansNoDirectories) {
    EXPECT_FALSE(userDirectories(Platform::MacOS, env({})).has_value());
    EXPECT_FALSE(userDirectories(Platform::Linux, env({{"XDG_DATA_HOME", "/data"}})).has_value());
    EXPECT_FALSE(userDirectories(Platform::Windows, env({})).has_value());
}

TEST(UserDirs, TheHostPlatformResolves) {
    // CI and developer machines always have a home folder.
    EXPECT_TRUE(userDirectories().has_value());
}
