#pragma once

// RAII guard that enables flush-to-zero (and denormals-are-zero on x86) for the
// current thread and restores the previous state on exit. Instantiate it at the
// top of every audio callback: inside a plugin the thread belongs to the host,
// so the previous mode must be restored (spec §3.3).

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace hep::dsp {

class ScopedFlushDenormals {
public:
    ScopedFlushDenormals() noexcept : saved_(read()) { write(saved_ | kFlushBits); }
    ~ScopedFlushDenormals() { write(saved_); }

    ScopedFlushDenormals(const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator=(const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals(ScopedFlushDenormals&&) = delete;
    ScopedFlushDenormals& operator=(ScopedFlushDenormals&&) = delete;

    static bool isFlushEnabled() noexcept { return (read() & kFlushBits) == kFlushBits; }

private:
#if defined(__aarch64__) // GCC/Clang inline assembly (MSVC on ARM64 is not a target yet)
    static constexpr std::uint64_t kFlushBits = std::uint64_t{1} << 24; // FPCR.FZ
    static std::uint64_t read() noexcept {
        std::uint64_t v = 0;
        asm volatile("mrs %0, fpcr" : "=r"(v));
        return v;
    }
    static void write(std::uint64_t v) noexcept { asm volatile("msr fpcr, %0" : : "r"(v)); }
#elif defined(__x86_64__) || defined(_M_X64)
    static constexpr std::uint64_t kFlushBits = 0x8040; // MXCSR FTZ | DAZ
    static std::uint64_t read() noexcept { return _mm_getcsr(); }
    static void write(std::uint64_t v) noexcept { _mm_setcsr(static_cast<unsigned>(v)); }
#else
    static constexpr std::uint64_t kFlushBits = 0;
    static std::uint64_t read() noexcept { return 0; }
    static void write(std::uint64_t) noexcept {}
#endif

    std::uint64_t saved_;
};

} // namespace hep::dsp
