// The plugin library's entry points and factory. plugin_entry_export.cpp turns
// them into the exported clap_entry; clap-wrapper links the same functions into
// the VST3 and AUv2 builds.

#include "plugin_entry.hpp"

#include "hep_plugin.hpp"
#include "plugin_log.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <cstring>
#include <filesystem>
#include <string>

namespace {

std::filesystem::path g_resources;

// The file of this code itself (the CLAP, the VST3 or the AU binary): some hosts give
// no path to clap_entry.init (an AU loaded out of process gets an empty one).
std::filesystem::path ownBinary() {
#if defined(_WIN32)
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&ownBinary), &module)) {
        return {};
    }
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    path.resize(n);
    return std::filesystem::path(path);
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<const void*>(&ownBinary), &info) == 0 || info.dli_fname == nullptr) return {};
    return std::filesystem::path(info.dli_fname);
#endif
}

// The Resources folder for a plugin path: macOS <bundle>/Contents/Resources (from the
// bundle or from the binary inside it); elsewhere a Resources folder next to the binary.
std::filesystem::path resourcesFrom(const std::filesystem::path& path) {
    std::error_code ec;
    if (path.empty()) return {};
    if (std::filesystem::is_directory(path / "Contents" / "Resources", ec)) return path / "Contents" / "Resources";
    const auto parent = path.parent_path(); // .../Contents/MacOS or the folder of a .clap/.vst3 binary
    if (std::filesystem::is_directory(parent.parent_path() / "Resources", ec) && parent.filename() == "MacOS") {
        return parent.parent_path() / "Resources";
    }
    if (std::filesystem::is_directory(parent / "Resources", ec)) return parent / "Resources";
    return {};
}

std::filesystem::path resourcesOf(const char* pluginPath) {
    auto found = resourcesFrom(pluginPath ? std::filesystem::path(pluginPath) : std::filesystem::path());
    if (found.empty()) found = resourcesFrom(ownBinary());
    hep::plugin::logLine("resources in '" + found.string() + "' (host gave '" + (pluginPath ? pluginPath : "") + "')");
    return found;
}

std::uint32_t count(const clap_plugin_factory_t*) { return 1; }

const clap_plugin_descriptor_t* descriptor(const clap_plugin_factory_t*, std::uint32_t index) {
    return index == 0 ? hep::plugin::HepPlugin::descriptor() : nullptr;
}

const clap_plugin_t* create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    if (!clap_version_is_compatible(host->clap_version) || std::strcmp(id, hep::plugin::HepPlugin::descriptor()->id) != 0) {
        return nullptr;
    }
    // An AU host may create the plugin before clap_entry.init: find the bundle now.
    if (g_resources.empty()) g_resources = resourcesOf(nullptr);
    auto* plugin = new hep::plugin::HepPlugin(host, g_resources); // owned by the host: clap_plugin.destroy deletes it
    return plugin->clapPlugin();
}

const clap_plugin_factory_t kFactory = {count, descriptor, create};

} // namespace

bool hep_entry_init(const char* pluginPath) {
    g_resources = resourcesOf(pluginPath);
    return true;
}

void hep_entry_deinit() {}

const void* hep_entry_get_factory(const char* factoryId) {
    return std::strcmp(factoryId, CLAP_PLUGIN_FACTORY_ID) == 0 ? &kFactory : nullptr;
}
