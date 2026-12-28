#pragma once

// Hephaestus as a CLAP plugin, local mode (ADR-0006 §5): the engine runs inside
// the plugin, the DAW's audio goes through it, the state saved in the project is
// the graph document. VST3 and AUv2 come from the same code through clap-wrapper.
//
// Stereo in, stereo out. The window is the editor page in a WebView, talking to
// this instance through the window itself (editor_bridge.hpp): no socket.

#include "hep/plugin/local_engine.hpp"

#include <clap/clap.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace hep::plugin {

class EditorBridge;
class PluginView;

class HepPlugin {
public:
    // resources: the folder holding ui/ and graphs/ (inside the bundle).
    HepPlugin(const clap_host_t* host, std::filesystem::path resources);
    ~HepPlugin();
    HepPlugin(const HepPlugin&) = delete;
    HepPlugin& operator=(const HepPlugin&) = delete;

    const clap_plugin_t* clapPlugin() const noexcept { return &plugin_; }
    static const clap_plugin_descriptor_t* descriptor();

private:
    // clap_plugin callbacks (static trampolines in hep_plugin.cpp).
    bool init();
    bool activate(double sampleRate, std::uint32_t minFrames, std::uint32_t maxFrames);
    void deactivate();
    clap_process_status process(const clap_process_t* process);
    const void* extension(const char* id);
    void onMainThread();
    void requestRestartIfLatencyChanged();

    // Extensions.
    bool saveState(const clap_ostream_t* stream);
    bool loadState(const clap_istream_t* stream);
    std::uint32_t latency();
    bool setRenderMode(clap_plugin_render_mode mode);

    // Host parameters: the macro slots (plugin_params.cpp).
    static const void* paramsExtension();
    bool paramInfo(std::uint32_t index, clap_param_info_t* info);
    void applyEvent(const clap_event_header_t* event);
    void flush(const clap_input_events_t* in);
    void onMacrosChanged();
    void rescanParams();
    void runAudio(const clap_process_t* process, std::uint32_t from, std::uint32_t to);

    // The window (plugin_gui.cpp).
    static const void* guiExtension();
    bool guiCreate();
    void guiDestroy();
    bool guiSetParent(const clap_window_t* window);
    bool guiSetSize(std::uint32_t width, std::uint32_t height);
    bool guiShow(bool visible);

    const clap_host_t* host_;
    std::filesystem::path resources_;
    clap_plugin_t plugin_{};
    std::unique_ptr<LocalEngine> engine_;
    std::unique_ptr<EditorBridge> bridge_;
    std::unique_ptr<PluginView> view_;

    std::atomic<bool> offline_{false};
    std::atomic<std::uint32_t> reportedLatency_{0};
    std::uint32_t restartRequestedFor_ = 0; // main thread: the latency a restart was already asked for
    std::atomic<bool> latencyCallbackPending_{false};
    std::atomic<bool> macrosChangedPending_{false};
    std::atomic<std::uint32_t> restartAskedAudio_{0}; // audio thread: the latency it already woke the main thread for
    bool active_ = false; // main thread
    std::uint32_t guiWidth_ = 1280;
    std::uint32_t guiHeight_ = 820;
};

} // namespace hep::plugin
