// ASIO as a hep::audio::AudioSystem.

#include "asio_driver.hpp"
#include "asio_stream.hpp"
#include "host_thread.hpp"

#include "hep/asio/asio.hpp"

#include <stdexcept>

namespace hep::asio {
namespace {

class AsioSystem final : public audio::AudioSystem {
public:
    std::string driver() const override { return kDriver; }
    std::string name() const override { return "ASIO"; }
    std::vector<audio::DeviceInfo> enumerateDevices() override {
        return detail::onHostThread([] { return detail::enumerateDevices(); });
    }
    // One driver per process: two interfaces cannot be joined.
    bool canPairDevices() const noexcept override { return false; }
    std::unique_ptr<audio::DevicePair> pairDevices(const std::string&, const std::string&, double) override {
        throw std::runtime_error("ASIO uses one interface for inputs and outputs: pick a single device");
    }
    std::unique_ptr<audio::AudioStream> openStream(const audio::StreamConfig& config,
                                                   audio::AudioCallback& callback) override {
        return std::make_unique<detail::AsioStream>(config, callback);
    }
};

} // namespace

std::unique_ptr<audio::AudioSystem> createSystem() { return std::make_unique<AsioSystem>(); }

} // namespace hep::asio
