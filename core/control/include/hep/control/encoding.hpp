#pragma once

// Byte encodings of the control plane: SHA-256 (asset ids) and base64 (files
// uploaded over the text protocol). Control thread only.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

// SHA-256 (FIPS 180-4) as 64 lower-case hex digits.
std::string sha256Hex(std::span<const std::uint8_t> bytes);

// Strict RFC 4648 base64 (standard alphabet, padded, no whitespace).
// Empty optional on any malformed input.
std::optional<std::vector<std::uint8_t>> base64Decode(std::string_view text);
std::string base64Encode(std::span<const std::uint8_t> bytes);

} // namespace hep::control
