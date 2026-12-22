#include "synth_descriptor.hpp"
#include "hep/engine/nodes/synth_node.hpp"

#include <string>
#include <vector>

namespace hep::nodes::synth {
namespace {

constexpr double kSmoothingMs = 20.0;

std::vector<std::string> waveLabels() { return {"Saw", "Square", "Triangle", "Sine"}; }

ParamDescriptor percent(const char* id, const char* name, double def, const char* group) {
    return continuousParam(id, name, "%", 0.0, 100.0, def, 0.0).withDecimals(0).withGroup(group);
}

ParamDescriptor ms(const char* id, const char* name, double lo, double hi, double def, const char* group) {
    return continuousParam(id, name, "ms", lo, hi, def, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup(group);
}

std::vector<ParamDescriptor> mainParams() {
    return {
        enumParam("source", "Source", {"Oscillators", "Guitar", "Both"}, SynthNode::kOscillators)
            .withDescription("Oscillators follow the note you play (single notes); Guitar reshapes your own signal (chords, pads)"),
        continuousParam("cutoff", "Cutoff", "Hz", 40.0, 12000.0, 1500.0, kSmoothingMs).withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("resonance", "Resonance", "%", 0.0, 100.0, 20.0, kSmoothingMs).withDecimals(0),
        continuousParam("filter_env", "Filter Env", "%", -100.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("How far each note opens the filter (negative closes it)"),
        continuousParam("glide", "Glide", "ms", 0.0, 1000.0, 40.0, 0.0).withDecimals(0)
            .withDescription("Slide time between legato notes"),
        continuousParam("level", "Synth", "dB", kSilentDb, 12.0, 0.0, kSmoothingMs).withDecimals(1)
            .withDescription("Synth level; minimum = off"),
        continuousParam("dry", "Dry", "dB", kSilentDb, 0.0, kSilentDb, kSmoothingMs).withDecimals(1)
            .withDescription("Guitar level mixed in; minimum = off"),
    };
}

std::vector<ParamDescriptor> sourceParams() {
    return {
        enumParam("wave1", "Wave 1", waveLabels(), 0).withGroup("Oscillators"),
        enumParam("wave2", "Wave 2", waveLabels(), 0).withGroup("Oscillators"),
        continuousParam("interval", "Interval", "st", -24.0, 24.0, 0.0, 0.0).withStep(1.0).withDecimals(0)
            .withGroup("Oscillators").withDescription("Oscillator 2 pitch, in semitones"),
        continuousParam("detune", "Detune", "ct", 0.0, 50.0, 8.0, 0.0).withDecimals(0).withGroup("Oscillators"),
        percent("osc_mix", "Osc Mix", 50.0, "Oscillators").withDescription("Balance between oscillator 1 and 2"),
        percent("sub", "Sub", 0.0, "Oscillators").withDescription("Square one octave down"),
        percent("noise", "Noise", 0.0, "Oscillators"),
        continuousParam("octave", "Octave", "", -2.0, 2.0, 0.0, 0.0).withStep(1.0).withDecimals(0).withGroup("Oscillators"),
        percent("direct", "Direct", 100.0, "Guitar").withDescription("Your guitar, levelled (sustains like a pad)"),
        percent("octave_down", "Octave Down", 0.0, "Guitar"),
        percent("octave_up", "Octave Up", 0.0, "Guitar"),
        percent("square", "Square", 0.0, "Guitar").withDescription("Your guitar squared up: a fuzzy synth wave"),
    };
}

std::vector<ParamDescriptor> shapeParams() {
    return {
        enumParam("filter", "Filter", {"LP 24", "LP 12", "BP", "HP"}, SynthNode::kLowpass24).withGroup("Filter"),
        ms("filter_decay", "Filter Decay", 10.0, 5000.0, 400.0, "Filter"),
        percent("keytrack", "Key Track", 50.0, "Filter").withDescription("Cutoff follows the note"),
        ms("attack", "Attack", 1.0, 5000.0, 5.0, "Envelope"),
        ms("decay", "Decay", 10.0, 5000.0, 300.0, "Envelope"),
        percent("sustain", "Sustain", 80.0, "Envelope"),
        ms("release", "Release", 10.0, 8000.0, 300.0, "Envelope"),
        percent("velocity", "Velocity", 50.0, "Envelope").withDescription("How much picking strength sets the level and the filter"),
        percent("dynamics", "Dynamics", 0.0, "Envelope").withDescription("The level follows the string as it decays instead of a steady sustain"),
        continuousParam("lfo_rate", "LFO Rate", "Hz", 0.1, 12.0, 5.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(1).withGroup("Modulation"),
        continuousParam("vibrato", "Vibrato", "ct", 0.0, 100.0, 0.0, 0.0).withDecimals(0).withGroup("Modulation")
            .withDescription("Pitch vibrato depth; fades in after each pick"),
        percent("wobble", "Wobble", 0.0, "Modulation").withDescription("The LFO moves the filter (up to ±2 octaves)"),
        percent("ensemble", "Ensemble", 25.0, "Stereo").withDescription("String-machine chorus: lush and stereo"),
        percent("width", "Width", 100.0, "Stereo"),
        continuousParam("sensitivity", "Threshold", "dB", -70.0, -20.0, -50.0, 0.0).withDecimals(0).withGroup("Tracking")
            .withDescription("Input level that starts a note: lower for soft playing, higher to ignore noise"),
    };
}

} // namespace

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = SynthNode::kTypeId;
    d.name = "Synth";
    d.category = "synth";
    d.version = 2; // v2: source, guitar voice, dynamics, LFO, ensemble; stereo out
    d.description = "Guitar synth: oscillators that follow your note, or your own guitar reshaped into pads";
    d.numInputs = inputs;
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    for (auto part : {mainParams(), sourceParams(), shapeParams()}) d.params.insert(d.params.end(), part.begin(), part.end());
    d.meters = {
        {"midi", "Note", "", MeterKind::Value, -1.0, 127.0},
        {"env", "Env", "", MeterKind::Value, 0.0, 1.0},
    };
    return d;
}

} // namespace hep::nodes::synth
