// The plugin library's entry points and factory. plugin_entry_export.cpp turns
// them into the exported clap_entry; clap-wrapper links the same functions into
// the VST3 and AUv2 builds.

#include "plugin_entry.hpp"

#include "hep_plugin.hpp"

#include <cstring>
#include <filesystem>
#include <string>

namespace {

std::filesystem::path g_resources;

// macOS: <bundle>/Contents/Resources. Elsewhere: a Resources folder next to the binary.
std::filesystem::path resourcesOf(const char* pluginPath) {
    const std::filesystem::path path = pluginPath ? std::filesystem::path(pluginPath) : std::filesystem::path();
    std::error_code ec;
    if (std::filesystem::is_directory(path / "Contents" / "Resources", ec)) return path / "Contents" / "Resources";
    return path.parent_path() / "Resources";
}

std::uint32_t count(const clap_plugin_factory_t*) { return 1; }

const clap_plugin_descriptor_t* descriptor(const clap_plugin_factory_t*, std::uint32_t index) {
    return index == 0 ? hep::plugin::HepPlugin::descriptor() : nullptr;
}

const clap_plugin_t* create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    if (!clap_version_is_compatible(host->clap_version) || std::strcmp(id, hep::plugin::HepPlugin::descriptor()->id) != 0) {
        return nullptr;
    }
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
