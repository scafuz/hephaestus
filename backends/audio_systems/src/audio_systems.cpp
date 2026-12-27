#include "hep/audio_systems/audio_systems.hpp"

#if defined(__APPLE__)
#include "hep/coreaudio/coreaudio.hpp"
#elif HEP_HAS_ALSA
#include "hep/alsa/alsa.hpp"
#elif defined(_WIN32)
#include "hep/wasapi/wasapi.hpp"
#if HEP_HAS_ASIO
#include "hep/asio/asio.hpp"
#endif
#endif

namespace hep::audio_systems {

Systems create() {
    Systems systems;
#if defined(__APPLE__)
    systems.push_back(coreaudio::createSystem());
#elif HEP_HAS_ALSA
    systems.push_back(alsa::createSystem());
#elif defined(_WIN32)
#if HEP_HAS_ASIO
    systems.push_back(asio::createSystem()); // first: the default for audio interfaces
#endif
    systems.push_back(wasapi::createSystem());
#endif
    return systems;
}

audio::AudioSystem* find(const Systems& systems, const std::string& driver) noexcept {
    for (const auto& s : systems) {
        if (driver.empty() || s->driver() == driver) return s.get();
    }
    return nullptr;
}

} // namespace hep::audio_systems
