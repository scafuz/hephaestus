// The plugin's diagnostics. A host may run the plugin in a process whose stderr
// goes nowhere (GarageBand's AU hosting service): on macOS the lines go to the
// unified log (Console.app, `log show --predicate 'eventMessage CONTAINS "hephaestus"'`).
#pragma once

#include <iostream>
#include <string>

#if defined(__APPLE__)
#include <os/log.h>
#endif

namespace hep::plugin {

inline void logLine(const std::string& text) {
#if defined(__APPLE__)
    os_log(OS_LOG_DEFAULT, "hephaestus: %{public}s", text.c_str());
#else
    std::cerr << "hephaestus: " << text << "\n";
#endif
}

} // namespace hep::plugin
