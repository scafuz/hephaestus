// WinMM inputs: every midiIn device opened with a callback. Device ids shift
// when one is plugged or unplugged, so refresh() reopens everything when the
// list of names changes. SysEx (MIM_LONGDATA) is not read: no buffers queued.

#include "hep/midi_io/midi_inputs.hpp"
#include "hep/midi_io/wire.hpp"

#include <windows.h>
#include <mmsystem.h>

#include <iostream>

namespace hep::midi_io {
namespace {

std::string utf8(const wchar_t* text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    return out;
}

struct Connection {
    std::string name;
    InputQueue* queue = nullptr;
    HMIDIIN handle = nullptr;
};

void CALLBACK onInput(HMIDIIN, UINT message, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR) {
    if (message != MIM_DATA) return;
    const auto* c = reinterpret_cast<const Connection*>(instance);
    std::uint8_t bytes[3];
    const std::size_t n = shortMessageToBytes(static_cast<std::uint32_t>(param1), bytes);
    if (n > 0) c->queue->push(c->name, bytes, n);
}

std::vector<std::string> deviceNames() {
    std::vector<std::string> names;
    const UINT count = midiInGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIINCAPSW caps{};
        names.push_back(midiInGetDevCapsW(i, &caps, sizeof caps) == MMSYSERR_NOERROR ? utf8(caps.szPname) : "MIDI input");
    }
    return uniqueNames(names);
}

class WinMmInputs final : public MidiInputs {
public:
    WinMmInputs() = default;
    ~WinMmInputs() override { closeAll(); }
    WinMmInputs(const WinMmInputs&) = delete;
    WinMmInputs& operator=(const WinMmInputs&) = delete;

    std::vector<std::string> refresh() override {
        const auto names = deviceNames();
        if (names == names_) return names;
        closeAll();
        names_ = names;
        for (UINT i = 0; i < names.size(); ++i) open(i, names[i]);
        return names;
    }
    const char* systemName() const noexcept override { return "WinMM"; }

private:
    void open(UINT id, const std::string& name) {
        auto c = std::make_unique<Connection>(Connection{name, &queue_, nullptr});
        HMIDIIN h = nullptr;
        if (midiInOpen(&h, id, reinterpret_cast<DWORD_PTR>(&onInput), reinterpret_cast<DWORD_PTR>(c.get()), CALLBACK_FUNCTION) !=
            MMSYSERR_NOERROR) {
            std::cerr << "midi: cannot open '" << name << "' (another program may be using it)\n";
            return;
        }
        c->handle = h;
        midiInStart(h);
        connections_.push_back(std::move(c));
    }
    void closeAll() {
        for (auto& c : connections_) {
            midiInStop(c->handle);
            midiInReset(c->handle);
            midiInClose(c->handle); // no callback runs after this returns
        }
        connections_.clear();
    }

    std::vector<std::string> names_;
    std::vector<std::unique_ptr<Connection>> connections_;
};

} // namespace

std::unique_ptr<MidiInputs> createMidiInputs() { return std::make_unique<WinMmInputs>(); }

} // namespace hep::midi_io
