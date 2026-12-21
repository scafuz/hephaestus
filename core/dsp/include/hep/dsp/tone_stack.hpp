#pragma once

// Passive guitar-amp tone stack (treble/bass/mid pots, three capacitors, the
// "FMV" network) as its analytic third-order transfer function (D. Yeh and
// J. Smith, tone-stack discretization paper, DAFx 2006),
// discretised with the bilinear transform. Component values make the family:
// a scooped American-style stack, a flatter British-style one, and so on.
// Coefficients are computed off the sample loop (control rate).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace hep::dsp {

// R1 treble pot, R2 bass pot, R3 mid pot, R4 slope resistor; C1 treble cap,
// C2 bass cap, C3 mid cap (ohms, farads).
struct ToneStackParts {
    double r1, r2, r3, r4, c1, c2, c3;
};

namespace tonestack {
inline constexpr double kK = 1e3;
inline constexpr double kM = 1e6;
inline constexpr double kP = 1e-12;
inline constexpr double kN = 1e-9;
// Keep in step with TONE_STACKS in ui/editor/js/viz-model.js.
inline constexpr ToneStackParts kAmerican{250 * kK, 250 * kK, 10 * kK, 100 * kK, 250 * kP, 100 * kN, 47 * kN}; // deep mid scoop
inline constexpr ToneStackParts kBritish{220 * kK, 1 * kM, 22 * kK, 33 * kK, 470 * kP, 22 * kN, 22 * kN};     // flatter, mid-forward
inline constexpr ToneStackParts kTopBoost{1 * kM, 1 * kM, 10 * kK, 100 * kK, 50 * kP, 22 * kN, 22 * kN};     // bright, wide treble
inline constexpr ToneStackParts kModern{250 * kK, 1 * kM, 25 * kK, 100 * kK, 250 * kP, 47 * kN, 22 * kN};    // V-shaped, wide mid range
inline constexpr ToneStackParts kBass{250 * kK, 1 * kM, 25 * kK, 47 * kK, 470 * kP, 47 * kN, 22 * kN};       // full lows
} // namespace tonestack

// Third-order polynomial coefficients, lowest power first.
struct ToneStackPoly {
    std::array<double, 4> b{};
    std::array<double, 4> a{};
};

// Discrete filter: y = (B0 + B1 z⁻¹ + B2 z⁻² + B3 z⁻³) / (1 + A1 z⁻¹ + A2 z⁻² + A3 z⁻³).
struct ToneStackCoeffs {
    std::array<double, 4> b{1.0, 0.0, 0.0, 0.0};
    std::array<double, 4> a{1.0, 0.0, 0.0, 0.0};
};

// Audio (log) taper of the bass pot: 0.5 on the knob ≈ 9 % of the track.
inline double audioTaper(double x) noexcept { return (std::pow(10.0, 2.0 * std::clamp(x, 0.0, 1.0)) - 1.0) / 99.0; }

// s-domain polynomials for knob positions 0..1 (bass gets the audio taper).
inline ToneStackPoly toneStackPoly(const ToneStackParts& p, double bass, double mid, double treble) noexcept {
    const double l = audioTaper(bass);
    const double m = std::clamp(mid, 0.0, 1.0);
    const double t = std::clamp(treble, 0.0, 1.0);
    const double R1 = p.r1, R2 = p.r2, R3 = p.r3, R4 = p.r4, C1 = p.c1, C2 = p.c2, C3 = p.c3;
    const double C123 = C1 * C2 * C3;
    ToneStackPoly s;
    s.b[1] = t * C1 * R1 + m * C3 * R3 + l * (C1 * R2 + C2 * R2) + (C1 * R3 + C2 * R3);
    s.b[2] = t * (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
             m * (C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
             l * (C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4) + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) +
             (C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4);
    s.b[3] = C123 * (l * m * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * (R1 * R3 * R3 + R3 * R3 * R4) +
                     m * (R1 * R3 * R3 + R3 * R3 * R4) + t * R1 * R3 * R4 - t * m * R1 * R3 * R4 + t * l * R1 * R2 * R4);
    s.a[0] = 1.0;
    s.a[1] = (C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4) + m * C3 * R3 + l * (C1 * R2 + C2 * R2);
    s.a[2] = m * (C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
             l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
             l * (C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4) +
             (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 +
              C2 * C3 * R3 * R4);
    s.a[3] = C123 * (l * m * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * (R1 * R3 * R3 + R3 * R3 * R4) +
                     m * (R3 * R3 * R4 + R1 * R3 * R3 - R1 * R3 * R4) + l * R1 * R2 * R4 + R1 * R3 * R4);
    return s;
}

// Bilinear transform, s = c·(1 − z⁻¹)/(1 + z⁻¹) with c = 2·fs.
inline ToneStackCoeffs toneStackCoeffs(const ToneStackParts& p, double sampleRate, double bass, double mid,
                                       double treble) noexcept {
    const ToneStackPoly s = toneStackPoly(p, bass, mid, treble);
    const double c = 2.0 * sampleRate;
    const double c2 = c * c;
    const double c3 = c2 * c;
    auto map = [&](const std::array<double, 4>& k) {
        return std::array<double, 4>{
            k[0] + k[1] * c + k[2] * c2 + k[3] * c3,
            3.0 * k[0] + k[1] * c - k[2] * c2 - 3.0 * k[3] * c3,
            3.0 * k[0] - k[1] * c - k[2] * c2 + 3.0 * k[3] * c3,
            k[0] - k[1] * c + k[2] * c2 - k[3] * c3,
        };
    };
    const auto B = map(s.b);
    const auto A = map(s.a);
    ToneStackCoeffs z;
    for (std::size_t i = 0; i < 4; ++i) {
        z.b[i] = B[i] / A[0];
        z.a[i] = A[i] / A[0];
    }
    return z;
}

// |H(j2πf)| in dB of the analytic (continuous-time) stack.
inline double toneStackMagnitudeDb(const ToneStackParts& p, double bass, double mid, double treble, double hz) noexcept {
    const ToneStackPoly s = toneStackPoly(p, bass, mid, treble);
    const std::complex<double> jw(0.0, 2.0 * 3.14159265358979323846 * hz);
    std::complex<double> num = 0.0;
    std::complex<double> den = 0.0;
    std::complex<double> pw = 1.0;
    for (std::size_t k = 0; k < 4; ++k) {
        num += s.b[k] * pw;
        den += s.a[k] * pw;
        pw *= jw;
    }
    return 20.0 * std::log10(std::max(std::abs(num / den), 1e-12));
}

// Third-order IIR, transposed direct form II, double state.
class ToneStack {
public:
    void setCoeffs(const ToneStackCoeffs& c) noexcept { c_ = c; }
    void reset() noexcept { s_.fill(0.0); }

    float process(float in) noexcept {
        const auto x = static_cast<double>(in);
        const double y = c_.b[0] * x + s_[0];
        s_[0] = c_.b[1] * x - c_.a[1] * y + s_[1];
        s_[1] = c_.b[2] * x - c_.a[2] * y + s_[2];
        s_[2] = c_.b[3] * x - c_.a[3] * y;
        return static_cast<float>(y);
    }

private:
    ToneStackCoeffs c_{};
    std::array<double, 3> s_{};
};

} // namespace hep::dsp
