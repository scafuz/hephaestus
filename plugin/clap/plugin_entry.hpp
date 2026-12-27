#pragma once

// Implemented in plugin_entry.cpp, exported by plugin_entry_export.cpp.
bool hep_entry_init(const char* pluginPath);
void hep_entry_deinit();
const void* hep_entry_get_factory(const char* factoryId);
