#include "hep/audio_systems/audio_systems.hpp"

#if defined(__APPLE__)
#include "hep/coreaudio/coreaudio.hpp"
#endif

namespace hep::audio_systems {

Systems create() {
    Systems systems;
#if defined(__APPLE__)
    systems.push_back(coreaudio::createSystem());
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
