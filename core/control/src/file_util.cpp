#include "file_util.hpp"

#include <atomic>
#include <cstdio>
#include <random>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace hep::control::detail {
namespace fs = std::filesystem;
namespace {

// A temporary name no other writer (thread or process) uses.
fs::path temporaryNameFor(const fs::path& target) {
    static std::atomic<std::uint64_t> counter{0};
    std::random_device rd;
    const std::uint64_t r = (std::uint64_t{rd()} << 32) ^ rd() ^ counter.fetch_add(1);
    return target.string() + "." + std::to_string(r) + ".tmp";
}

} // namespace

bool writeAtomically(const fs::path& target, std::span<const std::uint8_t> bytes) {
    const fs::path tmp = temporaryNameFor(target);
    std::FILE* f = std::fopen(tmp.string().c_str(), "wbx");
    if (!f) return false;
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fflush(f) == 0;
#ifndef _WIN32
    ok = ok && ::fsync(::fileno(f)) == 0;
#endif
    ok = std::fclose(f) == 0 && ok;
    std::error_code ec;
    if (ok) fs::rename(tmp, target, ec);
    if (!ok || ec) fs::remove(tmp, ec);
    return ok && !ec;
}


} // namespace hep::control::detail
