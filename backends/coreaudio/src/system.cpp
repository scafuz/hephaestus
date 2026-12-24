// CoreAudio as a hep::audio::AudioSystem.

#include "hep/coreaudio/coreaudio.hpp"

namespace hep::coreaudio {
namespace {

class CoreAudioSystem final : public audio::AudioSystem {
public:
    std::string driver() const override { return kDriver; }
    std::string name() const override { return "CoreAudio"; }
    std::vector<audio::DeviceInfo> enumerateDevices() override { return coreaudio::enumerateDevices(); }
    bool canPairDevices() const noexcept override { return true; }
    std::unique_ptr<audio::DevicePair> pairDevices(const std::string& inputUid, const std::string& outputUid,
                                                   double sampleRate) override {
        return std::make_unique<PairedDevice>(inputUid, outputUid, sampleRate);
    }
    std::unique_ptr<audio::AudioStream> openStream(const audio::StreamConfig& config,
                                                   audio::AudioCallback& callback) override {
        return std::make_unique<HalStream>(config, callback);
    }
};

} // namespace

std::unique_ptr<audio::AudioSystem> createSystem() { return std::make_unique<CoreAudioSystem>(); }

} // namespace hep::coreaudio
