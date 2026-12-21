#include "hep/control/asset_categories.hpp"

#include <algorithm>

namespace hep::control {

const std::vector<std::string>& irCategories() {
    static const std::vector<std::string> kTree = {
        "cabinets",
        "cabinets/guitar",
        "cabinets/guitar/1x12",
        "cabinets/guitar/2x12",
        "cabinets/guitar/4x12",
        "cabinets/bass",
        "cabinets/bass/1x15",
        "cabinets/bass/2x10",
        "cabinets/bass/4x10",
        "cabinets/bass/8x10",
        "instruments",
        "instruments/acoustic-guitar",
        "instruments/bass",
        "instruments/other",
        "reverbs",
        "reverbs/rooms",
        "reverbs/halls",
        "reverbs/churches",
        "reverbs/plates",
        "reverbs/springs",
        "reverbs/chambers",
        "microphones",
        "studio",
        "studio/preamps",
        "studio/equalizers",
        "studio/consoles",
        "speakers",
        "speakers/pa",
        "speakers/monitors",
        "correction",
        "correction/room",
        "correction/speakers",
        "correction/headphones",
        "experimental",
    };
    return kTree;
}

const std::vector<std::string>& namCategories() {
    static const std::vector<std::string> kTree = {
        "amps",
        "amps/clean",
        "amps/crunch",
        "amps/high-gain",
        "amps/bass",
        "full-rigs",
        "pedals",
        "pedals/boost",
        "pedals/overdrive",
        "pedals/distortion",
        "pedals/fuzz",
        "outboard",
        "experimental",
    };
    return kTree;
}

bool isValidCategory(AssetKind kind, std::string_view category) {
    if (category.empty()) return true;
    const auto& tree = kind == AssetKind::ImpulseResponse ? irCategories() : namCategories();
    return std::find(tree.begin(), tree.end(), category) != tree.end();
}

} // namespace hep::control
