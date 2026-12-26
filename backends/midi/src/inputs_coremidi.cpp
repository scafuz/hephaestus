// CoreMIDI inputs: one input port connected to every source, MIDI 1.0
// protocol (UMP event lists, macOS 11+). Sources come and go: refresh()
// connects new ones by their unique id.

#include "hep/midi_io/midi_inputs.hpp"
#include "hep/midi_io/wire.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

#include <future>
#include <iostream>
#include <map>
#include <thread>

namespace hep::midi_io {
namespace {

std::string displayName(MIDIEndpointRef endpoint) {
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &name) != noErr || name == nullptr) return "MIDI input";
    char buffer[256] = {};
    CFStringGetCString(name, buffer, sizeof buffer, kCFStringEncodingUTF8);
    CFRelease(name);
    return buffer[0] != '\0' ? buffer : "MIDI input";
}

// What a connected source hands to the receive block: its current name and the queue.
struct Connection {
    std::string name;
    InputQueue* queue = nullptr;
};

void deliver(const MIDIEventList* list, const Connection& c) {
    const MIDIEventPacket* packet = &list->packet[0];
    for (UInt32 p = 0; p < list->numPackets; ++p) {
        for (UInt32 w = 0; w < packet->wordCount;) {
            std::uint8_t bytes[3];
            const std::size_t n = umpToBytes(packet->words[w], bytes);
            if (n > 0) c.queue->push(c.name, bytes, n);
            w += static_cast<UInt32>(umpWords(packet->words[w]));
        }
        packet = MIDIEventPacketNext(packet);
    }
}

class CoreMidiInputs final : public MidiInputs {
public:
    // CoreMIDI tells a client about devices plugged in or out only through the
    // run loop of the thread that created it: that thread exists for this alone.
    CoreMidiInputs() {
        std::promise<void> ready;
        auto started = ready.get_future();
        thread_ = std::thread([this, &ready] {
            runLoop_ = CFRunLoopGetCurrent();
            open();
            ready.set_value();
            CFRunLoopRun();
        });
        started.wait();
    }
    ~CoreMidiInputs() override {
        if (client_ != 0) MIDIClientDispose(client_); // disposes the port and its connections first
        CFRunLoopStop(runLoop_);
        thread_.join();
    }
    CoreMidiInputs(const CoreMidiInputs&) = delete;
    CoreMidiInputs& operator=(const CoreMidiInputs&) = delete;

    std::vector<std::string> refresh() override {
        if (port_ == 0) return {};
        std::vector<std::pair<SInt32, MIDIEndpointRef>> present;
        std::vector<std::string> names;
        const ItemCount count = MIDIGetNumberOfSources();
        for (ItemCount i = 0; i < count; ++i) {
            const MIDIEndpointRef source = MIDIGetSource(i);
            SInt32 id = 0;
            if (source == 0 || MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &id) != noErr) continue;
            present.emplace_back(id, source);
            names.push_back(displayName(source));
        }
        names = uniqueNames(names);
        for (std::size_t i = 0; i < present.size(); ++i) connect(present[i].first, present[i].second, names[i]);
        return names;
    }
    const char* systemName() const noexcept override { return "CoreMIDI"; }

private:
    void open() {
        if (MIDIClientCreate(CFSTR("Hephaestus"), nullptr, nullptr, &client_) != noErr) {
            std::cerr << "midi: CoreMIDI is not available\n";
            return;
        }
        const OSStatus st = MIDIInputPortCreateWithProtocol(client_, CFSTR("Hephaestus in"), kMIDIProtocol_1_0, &port_,
                                                            ^(const MIDIEventList* list, void* refCon) {
                                                              deliver(list, *static_cast<const Connection*>(refCon));
                                                            });
        if (st != noErr) std::cerr << "midi: cannot open a CoreMIDI input port (" << st << ")\n";
    }

    // Connections live until the client is disposed: the receive block may still hold one.
    // A renamed source gets a new Connection: the MIDI thread may be reading the old one.
    void connect(SInt32 id, MIDIEndpointRef source, const std::string& name) {
        auto& c = connections_[id];
        if (c && c->name == name && connected_[id] == source) return;
        if (connected_[id] != 0) MIDIPortDisconnectSource(port_, connected_[id]);
        connected_[id] = 0;
        if (c) retired_.push_back(std::move(c));
        c = std::make_unique<Connection>(Connection{name, &queue_});
        if (MIDIPortConnectSource(port_, source, c.get()) == noErr) connected_[id] = source;
    }

    std::thread thread_;
    CFRunLoopRef runLoop_ = nullptr;
    MIDIClientRef client_ = 0;
    MIDIPortRef port_ = 0;
    std::map<SInt32, std::unique_ptr<Connection>> connections_;
    std::map<SInt32, MIDIEndpointRef> connected_;
    std::vector<std::unique_ptr<Connection>> retired_;
};

} // namespace

std::unique_ptr<MidiInputs> createMidiInputs() { return std::make_unique<CoreMidiInputs>(); }

} // namespace hep::midi_io
