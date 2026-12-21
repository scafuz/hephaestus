// dsp-cli asset import|list — the IR / NAM store (ADR-0003).
#include "cli_common.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace hep::cli {

namespace {

std::vector<std::uint8_t> readBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read '" + path + "'");
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int importFiles(control::AssetStore& store, const std::vector<std::string>& files) {
    int status = kExitOk;
    for (const std::string& file : files) {
        const auto r = store.import(file, readBytes(file));
        if (r.ok) {
            std::cout << control::assetInfoJson(r.info) << "\n";
        } else {
            std::cerr << file << ": " << r.code << ": " << r.message << "\n";
            status = kExitInvalid;
        }
    }
    return status;
}

} // namespace

int cmdAsset(const Args& args) {
    const auto& pos = args.positional();
    if (pos.empty() || (pos[0] != "import" && pos[0] != "list") || (pos[0] == "import" && pos.size() < 2)) {
        throw std::invalid_argument("usage: dsp-cli asset import <file>... | asset list [--assets DIR]");
    }
    const auto store = openAssets(args, nullptr, true);
    if (pos[0] == "import") return importFiles(*store, {pos.begin() + 1, pos.end()});
    for (const auto& info : store->list()) std::cout << control::assetInfoJson(info) << "\n";
    return kExitOk;
}

} // namespace hep::cli
