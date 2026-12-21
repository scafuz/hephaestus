#include "hep/dsp/impulse.hpp"

#include "hep/dsp/fft.hpp"
#include "hep/dsp/partitioned_convolver.hpp"
#include "hep/dsp/resample.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace hep::dsp {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGuitarLowHz = 100.0;
constexpr double kGuitarHighHz = 5000.0;
constexpr std::size_t kGuitarPoints = 64;
constexpr double kMaxNormalisationDb = 40.0;
constexpr double kPowerFloor = 1e-20; // -200 dB

struct PowerSpectrum {
    std::vector<double> power; // bins 0 .. fftSize / 2
    double binHz = 0.0;
};

PowerSpectrum powerSpectrum(const float* ir, std::size_t length, double sampleRate) {
    std::size_t size = 32;
    while (size < length || static_cast<double>(size) < sampleRate) size <<= 1;
    RealFft fft(size);
    AlignedFloats buffer(size);
    std::copy(ir, ir + length, buffer.data());
    fft.forwardOrdered(buffer.data(), buffer.data());
    PowerSpectrum spectrum;
    spectrum.binHz = sampleRate / static_cast<double>(size);
    spectrum.power.resize(size / 2 + 1);
    spectrum.power[0] = static_cast<double>(buffer[0]) * static_cast<double>(buffer[0]);
    spectrum.power[size / 2] = static_cast<double>(buffer[1]) * static_cast<double>(buffer[1]);
    for (std::size_t k = 1; k < size / 2; ++k) {
        const auto re = static_cast<double>(buffer[2 * k]);
        const auto im = static_cast<double>(buffer[2 * k + 1]);
        spectrum.power[k] = re * re + im * im;
    }
    return spectrum;
}

// Mean power over [f / spread, f * spread]; linear interpolation between the
// two nearest bins when the band holds none.
double bandPower(const PowerSpectrum& s, double hz, double spread) {
    const double last = static_cast<double>(s.power.size() - 1);
    const double lo = std::clamp(hz / spread / s.binHz, 0.0, last);
    const double hi = std::clamp(hz * spread / s.binHz, 0.0, last);
    const auto first = static_cast<std::size_t>(std::ceil(lo));
    const auto end = static_cast<std::size_t>(std::floor(hi));
    if (first <= end) {
        double sum = 0.0;
        for (std::size_t k = first; k <= end; ++k) sum += s.power[k];
        return sum / static_cast<double>(end - first + 1);
    }
    const double pos = std::clamp(hz / s.binHz, 0.0, last);
    const auto k = static_cast<std::size_t>(std::floor(pos));
    const std::size_t k1 = std::min(k + 1, s.power.size() - 1);
    const double t = pos - static_cast<double>(k);
    return s.power[k] * (1.0 - t) + s.power[k1] * t;
}

std::vector<double> logFrequencies(std::size_t points, double minHz, double maxHz) {
    std::vector<double> f(points);
    const double ratio = std::log(maxHz / minHz);
    for (std::size_t i = 0; i < points; ++i)
        f[i] = minHz * std::exp(ratio * static_cast<double>(i) / static_cast<double>(points - 1));
    return f;
}

void validateChannels(const std::vector<std::vector<float>>& channels, double fileRate, double engineRate) {
    if (channels.empty()) throw std::invalid_argument("prepareImpulse: no channels");
    for (const auto& c : channels)
        if (c.size() != channels.front().size()) throw std::invalid_argument("prepareImpulse: channel lengths differ");
    if (!(fileRate > 0.0) || !(engineRate > 0.0)) throw std::invalid_argument("prepareImpulse: invalid sample rate");
}

void fadeOutTail(std::vector<float>& channel, std::size_t fadeLength) {
    const std::size_t n = std::min(fadeLength, channel.size());
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i + 1) / static_cast<double>(n + 1); // 0 -> 1 along the fade
        channel[channel.size() - n + i] *= static_cast<float>(0.5 * (1.0 + std::cos(kPi * t)));
    }
}

// Keeps the first `length` samples of every channel.
std::vector<std::vector<float>> firstSamples(const std::vector<std::vector<float>>& channels, std::size_t length) {
    std::vector<std::vector<float>> out;
    out.reserve(channels.size());
    for (const auto& c : channels) out.emplace_back(c.begin(), c.begin() + static_cast<long>(std::min(length, c.size())));
    return out;
}

} // namespace

std::size_t trimmedLength(const std::vector<std::vector<float>>& channels, double thresholdDb) {
    float peak = 0.0f;
    for (const auto& c : channels)
        for (const float x : c) peak = std::max(peak, std::fabs(x));
    if (peak == 0.0f) return 0;
    const auto threshold = static_cast<float>(static_cast<double>(peak) * std::pow(10.0, thresholdDb / 20.0));
    std::size_t keep = 0;
    for (const auto& c : channels) {
        for (std::size_t i = c.size(); i > keep; --i) {
            if (std::fabs(c[i - 1]) > threshold) {
                keep = i;
                break;
            }
        }
    }
    return keep;
}

float loudnessNormalisationGain(const std::vector<std::vector<float>>& channels, double sampleRate) {
    const std::vector<double> freqs = logFrequencies(kGuitarPoints, kGuitarLowHz, kGuitarHighHz);
    const double spread = std::pow(kGuitarHighHz / kGuitarLowHz, 0.5 / static_cast<double>(kGuitarPoints - 1));
    double sum = 0.0;
    std::size_t count = 0;
    for (const auto& c : channels) {
        if (c.empty()) continue;
        const PowerSpectrum s = powerSpectrum(c.data(), c.size(), sampleRate);
        for (const double f : freqs) sum += bandPower(s, f, spread);
        count += freqs.size();
    }
    if (count == 0 || !(sum > 0.0)) return 1.0f;
    const double gainDb = std::clamp(-10.0 * std::log10(sum / static_cast<double>(count)), -kMaxNormalisationDb,
                                     kMaxNormalisationDb);
    return static_cast<float>(std::pow(10.0, gainDb / 20.0));
}

PreparedImpulse prepareImpulse(const std::vector<std::vector<float>>& channels, double fileRate, double engineRate,
                               const ImpulseOptions& options) {
    validateChannels(channels, fileRate, engineRate);
    const auto maxFrames = std::min(PartitionedConvolver::kMaxLength,
                                    static_cast<std::size_t>(std::max(0.0, options.maxSeconds) * engineRate));
    // Trim and roughly cap at the file rate first: resampling is the costly step.
    const std::size_t keepAtFile = trimmedLength(channels, options.trimThresholdDb);
    if (keepAtFile == 0) throw std::invalid_argument("prepareImpulse: impulse response is silent");
    const auto roughCap = static_cast<std::size_t>(std::ceil(static_cast<double>(maxFrames) * fileRate / engineRate)) + 64;

    PreparedImpulse result;
    result.sampleRate = engineRate;
    result.truncated = keepAtFile > roughCap;
    std::vector<std::vector<float>> work = firstSamples(channels, std::min(keepAtFile, roughCap));
    for (auto& c : work) c = resampleOffline(c, fileRate, engineRate);

    std::size_t keep = trimmedLength(work, options.trimThresholdDb);
    if (keep == 0) throw std::invalid_argument("prepareImpulse: impulse response is silent");
    if (keep > maxFrames) {
        keep = maxFrames;
        result.truncated = true;
    }
    result.channels = firstSamples(work, keep);
    if (result.truncated) {
        const auto fade = static_cast<std::size_t>(options.fadeOutSeconds * engineRate);
        for (auto& c : result.channels) fadeOutTail(c, fade);
    }
    result.normalisationGain = loudnessNormalisationGain(result.channels, engineRate);
    return result;
}

MagnitudeResponse impulseMagnitudeResponse(const float* ir, std::size_t length, double sampleRate, std::size_t points,
                                           double minHz, double maxHz) {
    if (points < 2 || !(sampleRate > 0.0) || !(minHz > 0.0) || !(maxHz > minHz))
        throw std::invalid_argument("impulseMagnitudeResponse: invalid arguments");
    if (length > 0 && ir == nullptr) throw std::invalid_argument("impulseMagnitudeResponse: null impulse response");
    const std::vector<double> freqs = logFrequencies(points, minHz, maxHz);
    const double spread = std::pow(maxHz / minHz, 0.5 / static_cast<double>(points - 1));
    const PowerSpectrum s = powerSpectrum(ir, length, sampleRate);
    MagnitudeResponse response;
    response.frequencies.reserve(points);
    response.magnitudeDb.reserve(points);
    for (const double f : freqs) {
        response.frequencies.push_back(static_cast<float>(f));
        response.magnitudeDb.push_back(static_cast<float>(10.0 * std::log10(std::max(bandPower(s, f, spread), kPowerFloor))));
    }
    return response;
}

} // namespace hep::dsp
