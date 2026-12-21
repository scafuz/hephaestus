#pragma once

// Message helpers shared by the protocol handler's sources (internal).

#include "hep/engine/compiled_graph.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace hep::control::detail {

using json = nlohmann::json;

// Server-side text (device names, paths) may hold invalid UTF-8: never throw on it.
inline std::string dumpSafe(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

inline json diagnosticsJson(const std::vector<Diagnostic>& ds) {
    json arr = json::array();
    for (const Diagnostic& d : ds) {
        arr.push_back({{"severity", d.severity == Diagnostic::Severity::Error ? "error" : "warning"},
                       {"path", d.path},
                       {"message", d.message}});
    }
    return arr;
}

inline std::string errorMessage(const std::string& idJson, const std::string& code, const std::string& message,
                         const std::vector<Diagnostic>& diagnostics = {}) {
    json msg = {{"type", "error"}, {"id", json::parse(idJson)}, {"code", code}, {"message", message}};
    if (!diagnostics.empty()) msg["diagnostics"] = diagnosticsJson(diagnostics);
    return dumpSafe(msg);
}

inline std::string ack(const std::string& idJson, json extra = json::object()) {
    extra["type"] = "ack";
    extra["id"] = json::parse(idJson);
    return dumpSafe(extra);
}

} // namespace hep::control::detail
