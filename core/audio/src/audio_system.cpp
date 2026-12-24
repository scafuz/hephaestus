#include "hep/audio/audio_system.hpp"

namespace hep::audio {

const char* streamFailure(const StreamStatus& status) noexcept {
    if (!status.deviceAlive) return kDeviceLost;
    if (status.sampleRateChanged) return kRateChanged;
    if (status.oversizedBuffers != 0) return kOversizedBuffer;
    return nullptr;
}

} // namespace hep::audio
