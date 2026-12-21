#pragma once

// The standard library tree of IR categories: where a file lives in the asset
// manager. Paths are fixed ids ("cabinets/guitar/4x12"); the UI translates
// them. "" means not filed yet. IRs and NAM models have separate trees.

#include "hep/engine/asset.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

// Every IR category, parents before children, in display order.
const std::vector<std::string>& irCategories();
// The same for NAM models (amps, pedals, full rigs, …).
const std::vector<std::string>& namCategories();

// "" or a category of the tree for that kind.
bool isValidCategory(AssetKind kind, std::string_view category);

} // namespace hep::control
