#include "hep/audio/device.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace hep::audio {
namespace {

using Severity = Diagnostic::Severity;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string describe(const DeviceInfo& d) {
    std::ostringstream ss;
    ss << "'" << d.name << "' (" << d.inputChannels << " in / " << d.outputChannels << " out";
    if (!d.transport.empty()) ss << ", " << d.transport;
    ss << ")";
    return ss.str();
}

std::string formatRate(double sr) {
    std::ostringstream ss;
    ss << sr;
    return ss.str();
}

std::string supportedRates(const DeviceInfo& d) {
    std::string out;
    for (const auto& r : d.sampleRates) {
        out += (out.empty() ? "" : ", ") + formatRate(r.minimum);
        if (r.maximum > r.minimum + 0.5) out += "-" + formatRate(r.maximum);
    }
    return out.empty() ? "none reported" : out;
}

constexpr double kCommonRates[] = {8000.0,  11025.0, 16000.0,  22050.0,  24000.0,  32000.0,  44100.0,
                                   48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0};
constexpr double kFullBandRate = 44100.0;

double wantedOrPreferred(const StreamRequest& req) { return req.sampleRate > 0.0 ? req.sampleRate : kPreferredSampleRate; }

bool usable(const DeviceInfo& d, const StreamRequest& req) {
    const bool hasPorts = req.outputOnly ? d.outputChannels > 0 : d.isFullDuplex();
    const bool hasRate = req.strictRate ? d.supportsSampleRate(req.sampleRate) : chooseSampleRate(d, req.sampleRate) > 0.0;
    return hasPorts && hasRate;
}

// A device with the rate asked for (or 48 kHz) beats an equal one without it.
long rateBonus(const DeviceInfo& d, const StreamRequest& req) { return d.supportsSampleRate(wantedOrPreferred(req)) ? 5 : 0; }

// Output-only: the system output (where the user is listening) wins.
long outputScore(const DeviceInfo& d, const StreamRequest& req) {
    long s = static_cast<long>(d.outputChannels) * 10 + rateBonus(d, req);
    if (d.isAggregate()) s -= 100000;
    if (d.isDefaultOutput) s += 10000;
    return s;
}

// Higher is better.
long score(const DeviceInfo& d, const StreamRequest& req) {
    long s = static_cast<long>(d.inputChannels + d.outputChannels) * 10 + rateBonus(d, req);
    if (d.isAggregate()) s -= 100000; // independent clocks: last resort only
    if (d.isDefaultInput) s += 2;
    if (d.isDefaultOutput) s += 1;
    return s;
}

// Rates worth choosing from: the common ones the device offers, else whatever it reports.
std::vector<double> candidateRates(const DeviceInfo& d) {
    std::vector<double> out;
    for (double r : kCommonRates) {
        if (d.supportsSampleRate(r)) out.push_back(r);
    }
    if (out.empty()) {
        for (const auto& r : d.sampleRates) {
            if (r.minimum > 0.0) out.push_back(r.minimum);
        }
    }
    if (out.empty() && d.currentSampleRate > 0.0) out.push_back(d.currentSampleRate);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// Closest on a log scale (an octave is an octave); ties go to the higher rate.
double closestRate(const std::vector<double>& rates, double target) {
    double best = 0.0;
    double bestDistance = 0.0;
    for (double r : rates) {
        const double distance = std::fabs(std::log(r / target));
        if (best == 0.0 || distance < bestDistance - 1e-12 || (std::fabs(distance - bestDistance) <= 1e-12 && r > best)) {
            best = r;
            bestDistance = distance;
        }
    }
    return best;
}

std::vector<const DeviceInfo*> findByRequest(const std::vector<DeviceInfo>& devices, const std::string& wanted) {
    std::vector<const DeviceInfo*> exact;
    std::vector<const DeviceInfo*> partial;
    const std::string needle = lower(wanted);
    for (const auto& d : devices) {
        if (d.uid == wanted || lower(d.name) == needle) {
            exact.push_back(&d);
        } else if (lower(d.name).find(needle) != std::string::npos) {
            partial.push_back(&d);
        }
    }
    return exact.empty() ? partial : exact;
}

const DeviceInfo* chooseDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& req, DeviceSelection& sel) {
    if (devices.empty()) {
        sel.errors.push_back({Severity::Error, "/device", "no audio devices found"});
        return nullptr;
    }
    if (!req.device.empty()) {
        const auto matches = findByRequest(devices, req.device);
        if (matches.empty()) {
            sel.errors.push_back({Severity::Error, "/device", "no device matches '" + req.device + "'"});
            return nullptr;
        }
        if (matches.size() > 1) {
            std::string names;
            for (const auto* d : matches) names += (names.empty() ? "" : ", ") + describe(*d) + " uid=" + d->uid;
            sel.errors.push_back({Severity::Error, "/device", "'" + req.device + "' is ambiguous: " + names});
            return nullptr;
        }
        return matches.front();
    }

    const auto rank = [&req](const DeviceInfo& d) { return req.outputOnly ? outputScore(d, req) : score(d, req); };
    const DeviceInfo* best = nullptr;
    for (const auto& d : devices) {
        if (usable(d, req) && (best == nullptr || rank(d) > rank(*best))) best = &d;
    }
    if (best == nullptr) {
        std::string names;
        for (const auto& d : devices) names += (names.empty() ? "" : ", ") + describe(d);
        sel.errors.push_back({Severity::Error, "/device",
                              std::string(req.outputOnly ? "no output device" : "no full-duplex device") +
                                  (req.strictRate ? " supports " + formatRate(req.sampleRate) + " Hz" : " found") +
                                  ". Connect the audio interface or pick one with --device. Found: " + names});
        return nullptr;
    }
    sel.notes.push_back({Severity::Warning, "/device", "selected " + describe(*best) + " automatically"});
    for (const auto& d : devices) {
        if (&d != best && usable(d, req) && rank(d) == rank(*best)) {
            sel.notes.push_back({Severity::Warning, "/device",
                                 "equivalent device " + describe(d) + " uid=" + d.uid +
                                     " also available: pass --device to choose explicitly"});
        }
    }
    return best;
}

std::uint32_t negotiateBuffer(const DeviceInfo& d, std::uint32_t wanted, DeviceSelection& sel) {
    std::uint32_t frames = wanted;
    if (d.minBufferFrames != 0 && frames < d.minBufferFrames) frames = d.minBufferFrames;
    if (d.maxBufferFrames != 0 && frames > d.maxBufferFrames) frames = d.maxBufferFrames;
    if (frames != wanted) {
        sel.notes.push_back({Severity::Warning, "/bufferFrames",
                             "buffer of " + std::to_string(wanted) + " frames not supported (range " +
                                 std::to_string(d.minBufferFrames) + "-" + std::to_string(d.maxBufferFrames) +
                                 "): using " + std::to_string(frames)});
    }
    return frames;
}

// Picks the stream rate and explains any departure from the request. 0 on error.
double negotiateRate(const DeviceInfo& d, const StreamRequest& req, DeviceSelection& sel) {
    if (req.strictRate && !d.supportsSampleRate(req.sampleRate)) {
        sel.errors.push_back({Severity::Error, "/sampleRate",
                              describe(d) + " does not support " + formatRate(req.sampleRate) +
                                  " Hz (supported: " + supportedRates(d) + "). No resampling is applied."});
        return 0.0;
    }
    const double rate = chooseSampleRate(d, req.sampleRate);
    if (rate <= 0.0) {
        sel.errors.push_back({Severity::Error, "/sampleRate", describe(d) + " reports no usable sample rate"});
        return 0.0;
    }
    if (rate != wantedOrPreferred(req)) {
        sel.notes.push_back({Severity::Warning, "/sampleRate",
                             formatRate(wantedOrPreferred(req)) + " Hz not offered by " + describe(d) + ": running at " +
                                 formatRate(rate) + " Hz (the engine follows the device, no resampling)"});
    }
    if (rate < kFullBandRate) {
        sel.notes.push_back({Severity::Warning, "/sampleRate",
                             "at " + formatRate(rate) + " Hz the audio band stops at " + formatRate(rate / 2000.0) + " kHz"});
    }
    return rate;
}

} // namespace

bool DeviceInfo::supportsSampleRate(double sr) const noexcept {
    return std::any_of(sampleRates.begin(), sampleRates.end(), [sr](const SampleRateRange& r) { return r.contains(sr); });
}

double chooseSampleRate(const DeviceInfo& device, double wanted) {
    if (wanted > 0.0 && device.supportsSampleRate(wanted)) return wanted;
    const auto rates = candidateRates(device);
    if (rates.empty()) return 0.0;
    if (wanted > 0.0) return closestRate(rates, wanted);
    if (device.supportsSampleRate(kPreferredSampleRate)) return kPreferredSampleRate;
    if (device.currentSampleRate > 0.0 &&
        (device.supportsSampleRate(device.currentSampleRate) || device.sampleRates.empty())) {
        return device.currentSampleRate;
    }
    return closestRate(rates, kPreferredSampleRate);
}

std::vector<double> commonSampleRates(const DeviceInfo& device) { return candidateRates(device); }

DeviceInfo pairDevices(const DeviceInfo& input, const DeviceInfo& output) {
    DeviceInfo pair;
    pair.uid = "pair:" + input.uid + "|" + output.uid;
    pair.name = input.name + " \u2192 " + output.name;
    pair.transport = "Aggregate";
    pair.driver = output.driver;
    pair.inputChannels = input.inputChannels;
    pair.outputChannels = output.outputChannels;
    const auto outputRates = candidateRates(output);
    for (double r : candidateRates(input)) {
        if (std::find(outputRates.begin(), outputRates.end(), r) != outputRates.end()) pair.sampleRates.push_back({r, r});
    }
    if (pair.supportsSampleRate(output.currentSampleRate)) pair.currentSampleRate = output.currentSampleRate;
    pair.minBufferFrames = std::max(input.minBufferFrames, output.minBufferFrames);
    pair.maxBufferFrames = input.maxBufferFrames == 0   ? output.maxBufferFrames
                           : output.maxBufferFrames == 0 ? input.maxBufferFrames
                                                         : std::min(input.maxBufferFrames, output.maxBufferFrames);
    pair.inputLatencyFrames = input.inputLatencyFrames;
    pair.inputSafetyOffsetFrames = input.inputSafetyOffsetFrames;
    pair.outputLatencyFrames = output.outputLatencyFrames;
    pair.outputSafetyOffsetFrames = output.outputSafetyOffsetFrames;
    pair.isDefaultInput = input.isDefaultInput;
    pair.isDefaultOutput = output.isDefaultOutput;
    return pair;
}

DeviceSelection selectDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& request) {
    DeviceSelection sel;
    const bool rateOk = std::isfinite(request.sampleRate) && request.sampleRate >= 0.0 &&
                        (request.sampleRate > 0.0 || !request.strictRate);
    if (!rateOk || request.bufferFrames == 0) {
        sel.errors.push_back({Severity::Error, "/", "sample rate must be >= 0 (0 = automatic) and buffer size > 0"});
        return sel;
    }
    const DeviceInfo* d = chooseDevice(devices, request, sel);
    if (d == nullptr) {
        return sel;
    }
    if (request.outputOnly ? d->outputChannels == 0 : !d->isFullDuplex()) {
        sel.errors.push_back({Severity::Error, "/device",
                              describe(*d) + (request.outputOnly ? " has no outputs"
                                                                 : " is not full duplex: one device with both inputs and "
                                                                   "outputs is required (aggregate devices are not used "
                                                                   "by default)")});
    }
    const double rate = sel.errors.empty() ? negotiateRate(*d, request, sel) : 0.0;
    if (d->isAggregate()) {
        sel.notes.push_back({Severity::Warning, "/device",
                             describe(*d) + " is an aggregate/virtual device: clocks may drift; not valid for "
                                            "reference measurements"});
    }
    if (!sel.errors.empty()) {
        return sel;
    }
    StreamConfig cfg;
    cfg.device = *d;
    cfg.sampleRate = rate;
    cfg.bufferFrames = negotiateBuffer(*d, request.bufferFrames, sel);
    cfg.inputChannels = request.outputOnly ? 0 : d->inputChannels;
    cfg.outputChannels = d->outputChannels;
    sel.config = std::move(cfg);
    return sel;
}

} // namespace hep::audio
