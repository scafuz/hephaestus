#pragma once

// File helpers shared by the control-side stores (internal).

#include <cstdint>
#include <filesystem>
#include <span>

namespace hep::control::detail {

// Writes a fresh file next to the target (created exclusively: an existing
// file or link there is never followed), flushes it to disk, then renames it:
// a reader never sees half a file, even after a crash.
bool writeAtomically(const std::filesystem::path& target, std::span<const std::uint8_t> bytes);

} // namespace hep::control::detail
