// WASAPI as a hep::audio::AudioSystem.

#include "devices.hpp"
#include "stream.hpp"

#include "hep/wasapi/wasapi.hpp"

#include <stdexcept>

namespace hep::wasapi {
namespace {

// A capture endpoint and a render endpoint run as one device. Nothing is
// created on the system: the stream opens both endpoints itself.
class EndpointPair final : public audio::DevicePair {
public:
    EndpointPair(const std::string& inputUid, const std::string& outputUid, double sampleRate)
        : inputUid_(inputUid), outputUid_(outputUid) {
        const auto input = detail::findDevice(inputUid);
        const auto output = detail::findDevice(outputUid);
        if (input.inputChannels == 0) throw std::runtime_error(input.name + " has no inputs");
        if (output.outputChannels == 0) throw std::runtime_error(output.name + " has no outputs");
        info_ = audio::pairDevices(input, output);
        if (!info_.supportsSampleRate(sampleRate)) {
            throw std::runtime_error(info_.name + ": both devices do not run at " +
                                     std::to_string(static_cast<long>(sampleRate)) + " Hz");
        }
        info_.currentSampleRate = sampleRate;
    }
    audio::DeviceInfo info() const override { return info_; }
    const std::string& inputUid() const noexcept override { return inputUid_; }
    const std::string& outputUid() const noexcept override { return outputUid_; }
    std::uint32_t outputOffset() const noexcept override { return 0; } // capture endpoints have no outputs

private:
    std::string inputUid_;
    std::string outputUid_;
    audio::DeviceInfo info_;
};

class WasapiSystem final : public audio::AudioSystem {
public:
    std::string driver() const override { return kDriver; }
    std::string name() const override { return "WASAPI"; }
    std::vector<audio::DeviceInfo> enumerateDevices() override { return detail::enumerateDevices(); }
    bool canPairDevices() const noexcept override { return true; }
    std::unique_ptr<audio::DevicePair> pairDevices(const std::string& inputUid, const std::string& outputUid,
                                                   double sampleRate) override {
        return std::make_unique<EndpointPair>(inputUid, outputUid, sampleRate);
    }
    std::unique_ptr<audio::AudioStream> openStream(const audio::StreamConfig& config,
                                                   audio::AudioCallback& callback) override {
        return std::make_unique<detail::WasapiStream>(config, callback);
    }
};

} // namespace

std::unique_ptr<audio::AudioSystem> createSystem() { return std::make_unique<WasapiSystem>(); }

} // namespace hep::wasapi
