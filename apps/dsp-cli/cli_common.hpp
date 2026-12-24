#pragma once

#include "hep/control/asset_store.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/engine.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hep::cli {

// Exit codes.
inline constexpr int kExitOk = 0;
inline constexpr int kExitInvalid = 1; // invalid graph / failed check
inline constexpr int kExitUsage = 2;   // bad command line or I/O error

// "--key value" options and positional arguments. Throws std::invalid_argument.
class Args {
public:
    Args(int argc, char** argv, int first);

    const std::vector<std::string>& positional() const { return positional_; }
    bool has(const std::string& key) const { return options_.count(key) != 0; }
    // Copy with one option set (an empty value removes it).
    Args with(const std::string& key, const std::string& value) const {
        Args copy = *this;
        if (value.empty()) {
            copy.options_.erase(key);
        } else {
            copy.options_[key] = value;
        }
        return copy;
    }
    std::string text(const std::string& key, const std::string& fallback) const;
    std::uint32_t uint(const std::string& key, std::uint32_t fallback, std::uint32_t minValue,
                       std::uint32_t maxValue) const;
    double number(const std::string& key, double fallback) const;
    // Comma separated list of positive integers, e.g. "32" or "7,64,13".
    std::vector<std::uint32_t> uintList(const std::string& key, const std::string& fallback) const;

private:
    std::vector<std::string> positional_;
    std::map<std::string, std::string> options_;
};

struct LoadedGraph {
    GraphDesc desc;
    std::unique_ptr<CompiledGraph> graph;
};

// The asset store: --assets DIR, else the default directory. Opened only when
// `always` or when the graph cites files, so plain renders touch no user folder.
std::unique_ptr<control::AssetStore> openAssets(const Args& args, const GraphDesc* graph, bool always = false);

// Reads, parses and compiles a graph file (assets from openAssets). Prints
// diagnostics to stderr and throws std::runtime_error on failure.
LoadedGraph loadGraph(const std::string& path, const PrepareSpec& spec, const Args& args);

std::string readTextFile(const std::string& path);

int cmdNodes(const Args& args);
int cmdValidate(const Args& args);
int cmdRender(const Args& args);
int cmdBench(const Args& args);
int cmdTones(const Args& args);
int cmdDevices(const Args& args);
int cmdRun(const Args& args);
int cmdProfile(const Args& args);
int cmdServe(const Args& args);

// `serve` for an embedding host (the desktop app): `ready` is called with the
// port once the server listens, before streaming starts. Returns when
// requestStop() is called (or a signal arrives), like cmdServe.
struct ServeHooks {
    std::function<void(int port)> ready;
};
int runServe(const Args& args, const ServeHooks& hooks);
int cmdAsset(const Args& args);

} // namespace hep::cli
