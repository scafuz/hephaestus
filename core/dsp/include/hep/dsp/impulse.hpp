#pragma once

// Impulse-response preparation for the convolver (control thread only:
// everything here allocates). Takes decoded channels at the file's rate and
// returns them ready for PartitionedConvolver at the engine rate.

#include <cstddef>
#include <vector>

namespace hep::dsp {

struct ImpulseOptions {
    double maxSeconds = 2.0;         // length cap at the engine rate (also capped to the convolver's maximum)
    double trimThresholdDb = -90.0;  // trailing samples below peak + this are dropped
    double fadeOutSeconds = 0.005;   // half-cosine fade applied only when the cap cuts the IR
};

struct PreparedImpulse {
    std::vector<std::vector<float>> channels; // engine rate, trimmed, capped; gain NOT applied
    double sampleRate = 0.0;
    // Multiply the convolver's output by this for about unity loudness on a
    // guitar signal: see loudnessNormalisationGain().
    float normalisationGain = 1.0f;
    bool truncated = false; // the length cap cut the IR
};

// Resamples (resampleOffline), trims trailing silence, caps the length and
// computes the normalisation gain (one gain for all channels, so the stereo
// balance is kept). Throws std::invalid_argument for no channels, channels of
// different lengths, non-positive rates or an IR that is silent everywhere.
PreparedImpulse prepareImpulse(const std::vector<std::vector<float>>& channels, double fileRate, double engineRate,
                               const ImpulseOptions& options = {});

// Number of leading samples to keep: up to the last sample, on any channel,
// above peak * 10^(thresholdDb / 20). 0 when every sample is zero.
std::size_t trimmedLength(const std::vector<std::vector<float>>& channels, double thresholdDb);

// Normalisation rule: the mean power gain |H(f)|^2 of the IR over 64
// log-spaced frequencies from 100 Hz to 5 kHz (where a guitar's energy is),
// averaged over the channels; gain = 1 / sqrt(mean), clamped to ±40 dB.
// A unit impulse gives 1; a cabinet IR whose passband sits at +12 dB gives
// about 0.25. 1 for an empty or silent set.
float loudnessNormalisationGain(const std::vector<std::vector<float>>& channels, double sampleRate);

struct MagnitudeResponse {
    std::vector<float> frequencies; // Hz, log-spaced
    std::vector<float> magnitudeDb; // 20 log10 |H|, floor -200 dB
};

// Magnitude response for the UI: `points` log-spaced frequencies from minHz to
// maxHz. Computed by FFT (zero-padded to at least 1 Hz resolution), each point
// the mean power over its own band (half a point spacing either side), so long
// reverberant IRs draw a smooth curve. Throws std::invalid_argument for
// points < 2, non-positive rate or 0 < minHz < maxHz violated.
MagnitudeResponse impulseMagnitudeResponse(const float* ir, std::size_t length, double sampleRate,
                                           std::size_t points = 128, double minHz = 20.0, double maxHz = 20000.0);

} // namespace hep::dsp
