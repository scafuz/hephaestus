#include "hep/dsp/fft.hpp"

#include <pffft.h>

#include <algorithm>
#include <climits>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace hep::dsp {

void AlignedFloats::Free::operator()(float* p) const noexcept { pffft_aligned_free(p); }

void AlignedFloats::allocate(std::size_t count) {
    data_.reset();
    size_ = 0;
    if (count == 0) return;
    auto* p = static_cast<float*>(pffft_aligned_malloc(count * sizeof(float)));
    if (p == nullptr) throw std::bad_alloc();
    data_.reset(p);
    size_ = count;
    zero();
}

void AlignedFloats::zero() noexcept {
    if (size_ > 0) std::fill(data_.get(), data_.get() + size_, 0.0f);
}

bool RealFft::isValidSize(std::size_t size) noexcept {
    if (size == 0 || size > static_cast<std::size_t>(INT_MAX)) return false;
    const int n = static_cast<int>(size);
    return n >= pffft_min_fft_size(PFFFT_REAL) && pffft_is_valid_size(n, PFFFT_REAL) != 0;
}

RealFft::RealFft(std::size_t size) : size_(size) {
    if (!isValidSize(size)) throw std::invalid_argument("RealFft: unsupported size " + std::to_string(size));
    setup_ = pffft_new_setup(static_cast<int>(size), PFFFT_REAL);
    if (setup_ == nullptr) throw std::bad_alloc();
    work_.allocate(size);
}

RealFft::~RealFft() {
    if (setup_ != nullptr) pffft_destroy_setup(setup_);
}

RealFft::RealFft(RealFft&& other) noexcept
    : setup_(std::exchange(other.setup_, nullptr)), work_(std::move(other.work_)),
      size_(std::exchange(other.size_, 0)) {}

RealFft& RealFft::operator=(RealFft&& other) noexcept {
    if (this != &other) {
        if (setup_ != nullptr) pffft_destroy_setup(setup_);
        setup_ = std::exchange(other.setup_, nullptr);
        work_ = std::move(other.work_);
        size_ = std::exchange(other.size_, 0);
    }
    return *this;
}

void RealFft::forward(const float* in, float* out) noexcept {
    pffft_transform(setup_, in, out, work_.data(), PFFFT_FORWARD);
}

void RealFft::forwardOrdered(const float* in, float* out) noexcept {
    pffft_transform_ordered(setup_, in, out, work_.data(), PFFFT_FORWARD);
}

void RealFft::inverse(const float* in, float* out) noexcept {
    pffft_transform(setup_, in, out, work_.data(), PFFFT_BACKWARD);
}

void RealFft::multiplyAccumulate(const float* a, const float* b, float* acc, float scale) const noexcept {
    pffft_zconvolve_accumulate(setup_, a, b, acc, scale);
}

} // namespace hep::dsp
