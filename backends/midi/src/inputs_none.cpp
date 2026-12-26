#include "hep/midi_io/midi_inputs.hpp"

namespace hep::midi_io {
namespace {

class NoInputs final : public MidiInputs {
public:
    std::vector<std::string> refresh() override { return {}; }
    const char* systemName() const noexcept override { return "none"; }
};

} // namespace

std::unique_ptr<MidiInputs> createMidiInputs() { return std::make_unique<NoInputs>(); }

} // namespace hep::midi_io
