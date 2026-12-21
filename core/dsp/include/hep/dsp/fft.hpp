#pragma once

// Thin RAII layer over PFFFT (real transforms, single precision). Construction
// allocates (control thread); the transform calls do not (audio thread safe).
// PFFFT is the same code on macOS and Linux, so results match bit for bit on
// the same SIMD width (ADR-0001). PFFFT itself stays a private dependency.

#include <cstddef>
#include <memory>

struct PFFFT_Setup;

namespace hep::dsp {

// SIMD-aligned float array (PFFFT needs 16-byte alignment). Allocates on
// construction / allocate() only; zero-filled.
class AlignedFloats {
public:
    AlignedFloats() = default;
    explicit AlignedFloats(std::size_t count) { allocate(count); }

    void allocate(std::size_t count);
    void zero() noexcept;
    float* data() noexcept { return data_.get(); }
    const float* data() const noexcept { return data_.get(); }
    std::size_t size() const noexcept { return size_; }
    float& operator[](std::size_t i) noexcept { return data_[i]; }
    float operator[](std::size_t i) const noexcept { return data_[i]; }

private:
    struct Free {
        void operator()(float* p) const noexcept;
    };
    std::unique_ptr<float[], Free> data_;
    std::size_t size_ = 0;
};

// Real FFT of a fixed size. Spectra are in PFFFT's internal ("unordered")
// layout, which is what multiplyAccumulate() expects; use forwardOrdered()
// when the bins themselves are needed (interleaved re/im, bin 0 holds DC in
// re and Nyquist in im).
class RealFft {
public:
    // Throws std::invalid_argument when PFFFT cannot transform this size
    // (must be a multiple of 32 factorable into 2, 3 and 5).
    explicit RealFft(std::size_t size);
    ~RealFft();
    RealFft(RealFft&&) noexcept;
    RealFft& operator=(RealFft&&) noexcept;
    RealFft(const RealFft&) = delete;
    RealFft& operator=(const RealFft&) = delete;

    static bool isValidSize(std::size_t size) noexcept;
    std::size_t size() const noexcept { return size_; }

    // All buffers hold size() floats, aligned (AlignedFloats); in and out may alias.
    void forward(const float* in, float* out) noexcept;
    void forwardOrdered(const float* in, float* out) noexcept;
    void inverse(const float* in, float* out) noexcept; // unscaled: inverse(forward(x)) = size * x
    // acc += a * b * scale (complex, unordered spectra).
    void multiplyAccumulate(const float* a, const float* b, float* acc, float scale) const noexcept;

private:
    PFFFT_Setup* setup_ = nullptr;
    AlignedFloats work_;
    std::size_t size_ = 0;
};

} // namespace hep::dsp
