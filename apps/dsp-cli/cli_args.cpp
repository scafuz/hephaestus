// Shared by the commands: arguments, files, the asset store, graphs.

#include "cli_common.hpp"

#include "hep/control/graph_json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace hep::cli {

Args::Args(int argc, char** argv, int first) {
    for (int i = first; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("--", 0) == 0) {
            if (i + 1 >= argc) {
                throw std::invalid_argument("option " + a + " needs a value");
            }
            options_[a.substr(2)] = argv[++i];
        } else {
            positional_.push_back(a);
        }
    }
}

std::string Args::text(const std::string& key, const std::string& fallback) const {
    const auto it = options_.find(key);
    return it == options_.end() ? fallback : it->second;
}

std::uint32_t Args::uint(const std::string& key, std::uint32_t fallback, std::uint32_t minValue,
                         std::uint32_t maxValue) const {
    const auto it = options_.find(key);
    if (it == options_.end()) {
        return fallback;
    }
    std::uint32_t v = 0;
    const char* b = it->second.data();
    const char* e = b + it->second.size();
    const auto [end, ec] = std::from_chars(b, e, v);
    if (ec != std::errc{} || end != e || v < minValue || v > maxValue) {
        throw std::invalid_argument("--" + key + " must be an integer in [" + std::to_string(minValue) + ", " +
                                    std::to_string(maxValue) + "]");
    }
    return v;
}

double Args::number(const std::string& key, double fallback) const {
    const auto it = options_.find(key);
    if (it == options_.end()) {
        return fallback;
    }
    std::size_t used = 0;
    double v = 0.0;
    try {
        v = std::stod(it->second, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used != it->second.size() || !std::isfinite(v)) {
        throw std::invalid_argument("--" + key + " must be a number");
    }
    return v;
}

std::vector<std::uint32_t> Args::uintList(const std::string& key, const std::string& fallback) const {
    std::vector<std::uint32_t> out;
    std::stringstream ss(text(key, fallback));
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::uint32_t v = 0;
        const auto [end, ec] = std::from_chars(item.data(), item.data() + item.size(), v);
        if (ec != std::errc{} || end != item.data() + item.size() || v == 0 || v > 65536) {
            throw std::invalid_argument("--" + key + " must be a comma separated list of integers in [1, 65536]");
        }
        out.push_back(v);
    }
    if (out.empty()) {
        throw std::invalid_argument("--" + key + " is empty");
    }
    return out;
}

std::string readTextFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error("cannot read '" + path + "'");
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::unique_ptr<control::AssetStore> openAssets(const Args& args, const GraphDesc* graph, bool always) {
    const bool cites = graph && std::any_of(graph->nodes.begin(), graph->nodes.end(), [](const NodeSpec& n) { return !n.assets.empty(); });
    if (!always && !cites && !args.has("assets")) return nullptr;
    const std::string dir = args.text("assets", control::AssetStore::defaultDirectory().string());
    return std::make_unique<control::AssetStore>(dir);
}

LoadedGraph loadGraph(const std::string& path, const PrepareSpec& spec, const Args& args) {
    auto parsed = control::parseGraphJson(readTextFile(path));
    if (!parsed.graph) {
        std::cerr << control::diagnosticsToJson(parsed.errors) << "\n";
        throw std::runtime_error("invalid graph document '" + path + "'");
    }
    const auto assets = openAssets(args, &*parsed.graph);
    auto compiled = compileGraph(*parsed.graph, NodeRegistry::withBuiltins(), spec, assets.get());
    if (!compiled.warnings.empty()) {
        std::cerr << control::diagnosticsToJson(compiled.warnings) << "\n";
    }
    if (!compiled.ok()) {
        std::cerr << control::diagnosticsToJson(compiled.errors) << "\n";
        throw std::runtime_error("graph '" + path + "' does not compile");
    }
    return {std::move(*parsed.graph), std::move(compiled.graph)};
}

} // namespace hep::cli
