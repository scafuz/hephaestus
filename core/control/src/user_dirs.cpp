#include "hep/control/user_dirs.hpp"

#include <cstdlib>
#include <string>
#include <utility>

namespace hep::control {
namespace fs = std::filesystem;

std::optional<UserDirectories> userDirectories(Platform platform, const EnvLookup& env) {
    switch (platform) {
    case Platform::MacOS: {
        const fs::path home = env("HOME");
        if (home.empty()) return std::nullopt;
        const fs::path root = home / "Library" / "Application Support" / "Hephaestus";
        return UserDirectories{root, root};
    }
    case Platform::Windows: {
        fs::path roaming;
        if (fs::path appData = env("APPDATA"); !appData.empty()) {
            roaming = std::move(appData);
        } else if (const fs::path profile = env("USERPROFILE"); !profile.empty()) {
            roaming = profile / "AppData" / "Roaming";
        } else {
            return std::nullopt;
        }
        return UserDirectories{roaming / "Hephaestus", roaming / "Hephaestus"};
    }
    case Platform::Linux: {
        const fs::path home = env("HOME");
        if (home.empty()) return std::nullopt;
        const fs::path data = env("XDG_DATA_HOME");
        const fs::path config = env("XDG_CONFIG_HOME");
        return UserDirectories{(data.empty() ? home / ".local" / "share" : data) / "hephaestus",
                               (config.empty() ? home / ".config" : config) / "hephaestus"};
    }
    }
    return std::nullopt;
}

std::optional<UserDirectories> userDirectories() {
#if defined(__APPLE__)
    constexpr Platform kHost = Platform::MacOS;
#elif defined(_WIN32)
    constexpr Platform kHost = Platform::Windows;
#else
    constexpr Platform kHost = Platform::Linux;
#endif
    return userDirectories(kHost, [](const char* name) -> fs::path {
#if defined(_WIN32)
        const std::wstring wide(name, name + std::char_traits<char>::length(name)); // names are ASCII
        wchar_t* value = nullptr;
        std::size_t size = 0;
        fs::path out;
        if (_wdupenv_s(&value, &size, wide.c_str()) == 0 && value != nullptr) out = value;
        std::free(value);
        return out;
#else
        const char* value = std::getenv(name);
        return value != nullptr ? fs::path(value) : fs::path();
#endif
    });
}

} // namespace hep::control
