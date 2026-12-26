#pragma once

// Bounds on untrusted JSON before it is turned into a DOM: nlohmann allocates
// per value and per nesting level, so a few MB of "[[[[…" or "[0,0,0,…" would
// cost gigabytes. jsonShapeWithin streams the text without building anything.

#include <cstddef>
#include <string_view>

namespace hep::control::detail {

struct JsonLimits {
    std::size_t maxDepth = 64;
    std::size_t maxValues = 1000000; // scalars + containers
};

// True if `text` is JSON within the limits (also false when it is not JSON).
bool jsonShapeWithin(std::string_view text, const JsonLimits& limits);

} // namespace hep::control::detail
