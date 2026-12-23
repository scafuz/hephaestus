#pragma once

// Musical scales for pitch correction: which MIDI notes belong to a key and
// scale, the nearest one to a (fractional) MIDI pitch, and snapping with
// hysteresis so a voice sitting between two notes does not flip between them.

#include <array>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

enum class Scale : std::uint8_t {
    Chromatic = 0,
    Major,
    Minor, // natural
    HarmonicMinor,
    MajorPentatonic,
    MinorPentatonic,
    Blues,
};
inline constexpr std::uint32_t kScaleCount = 7;

// Semitones in each scale, as a 12-bit mask from the key (bit 0 = the key itself).
inline constexpr std::array<std::uint16_t, kScaleCount> kScaleMasks = {
    0b1111'1111'1111, // chromatic
    0b1010'1011'0101, // major: 0 2 4 5 7 9 11
    0b0101'1010'1101, // natural minor: 0 2 3 5 7 8 10
    0b1001'1010'1101, // harmonic minor: 0 2 3 5 7 8 11
    0b0010'1001'0101, // major pentatonic: 0 2 4 7 9
    0b0100'1010'1001, // minor pentatonic: 0 3 5 7 10
    0b0100'1110'1001, // blues: 0 3 5 6 7 10
};

/** `key` 0..11 (C = 0). */
inline bool inScale(int midi, int key, Scale scale) noexcept {
    const int degree = ((midi - key) % 12 + 12) % 12;
    return (kScaleMasks[static_cast<std::uint32_t>(scale)] >> degree) & 1u;
}

/** Scale note nearest to `midi` (ties go up). */
inline int nearestInScale(double midi, int key, Scale scale) noexcept {
    const int centre = static_cast<int>(std::lround(midi));
    int best = centre;
    double bestDistance = 1e9;
    for (int offset = -6; offset <= 6; ++offset) {
        const int note = centre + offset;
        const double distance = std::fabs(midi - note);
        if (inScale(note, key, scale) && (distance < bestDistance || (distance == bestDistance && note > best))) {
            best = note;
            bestDistance = distance;
        }
    }
    return best;
}

/**
 * Target note for `midi` given the `current` one (−1 = none): the nearest scale
 * note, unless the current one is still within `hysteresis` semitones of being
 * the nearest.
 */
inline int snapNote(double midi, int current, int key, Scale scale, double hysteresis) noexcept {
    const int nearest = nearestInScale(midi, key, scale);
    if (current < 0 || nearest == current || !inScale(current, key, scale)) return nearest;
    const bool stillClose = std::fabs(midi - current) <= std::fabs(midi - nearest) + hysteresis;
    return stillClose ? current : nearest;
}

} // namespace hep::dsp
