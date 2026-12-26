// Hephaestus desktop app (macOS, Windows): the engine and the protocol server
// run in this process, a native window shows the editor (ADR-0004).
// Built twice: Hephaestus (the rig editor) and, with HEP_EDITION_LIVE,
// Hephaestus LIVE (the mixing console, ADR-0005); separate apps, separate files.
//
// The server listens on a free loopback port with a fresh token; the WebView
// loads the editor from the files shipped with the app and connects to it.
// Closing the window stops the stream and restores the audio device.

#include "app_menu.hpp"
#include "cli_common.hpp"
#include "desktop_resources.hpp"
#include "live_support.hpp"

#include "hep/control/block_presets.hpp"
#include "hep/control/audio_memory.hpp"
#include "hep/control/midi_service.hpp"
#include "hep/control/protocol.hpp"

#include "choc/gui/choc_DesktopWindow.h"
#include "choc/gui/choc_MessageLoop.h"
#include "choc/gui/choc_WebView.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr auto kStartTimeout = std::chrono::seconds(15);
constexpr int kWindowWidth = 1500;
constexpr int kWindowHeight = 940;
constexpr int kMinWidth = 1100;
constexpr int kMinHeight = 700;
#if defined(HEP_EDITION_LIVE)
constexpr hep::desktop::Edition kEdition = hep::desktop::Edition::Live;
#else
constexpr hep::desktop::Edition kEdition = hep::desktop::Edition::Rig;
#endif

fs::path executablePath() {
#if defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    return fs::weakly_canonical(fs::path(buffer.c_str()));
#elif defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(n);
    return fs::path(buffer);
#else
    return fs::canonical("/proc/self/exe");
#endif
}

// Contents/Resources inside the .app; the folder of the .exe on Windows.
fs::path resourcesDirectory() {
    const fs::path exe = executablePath();
#if defined(__APPLE__)
    return exe.parent_path().parent_path() / "Resources";
#else
    return exe.parent_path();
#endif
}

std::string readFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The server on its own thread; the port arrives through `ready`.
class Server {
public:
    Server(const fs::path& graph, const std::string& token, const hep::desktop::EditionInfo& edition) {
        std::vector<std::string> words{"serve", graph.string(), "--port", "0", "--token", token};
        // Each edition keeps its own library (rigs or shows) and MIDI settings.
        const fs::path library = hep::control::BlockPresetStore::defaultDirectory().parent_path() / edition.libraryDir;
        const fs::path midi = hep::control::MidiService::defaultFile().parent_path() / edition.midiFile;
        if (!library.parent_path().empty()) words.insert(words.end(), {"--rigs", library.string()});
        if (!midi.parent_path().empty()) words.insert(words.end(), {"--midi-settings", midi.string()});
        // ...and its own audio setup, reopened at the next start.
        const fs::path audio = hep::control::AudioMemory::defaultFile().parent_path() / edition.audioFile;
        if (!audio.parent_path().empty()) words.insert(words.end(), {"--audio-settings", audio.string()});
        thread_ = std::thread([this, words] { run(words); });
    }
    ~Server() { stop(); }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // The port, or -1 if the server did not start in time.
    int waitForPort() {
        if (port_.wait_for(kStartTimeout) != std::future_status::ready) return -1;
        return port_.get();
    }
    void stop() {
        hep::cli::requestStop();
        if (thread_.joinable()) thread_.join();
    }

private:
    void run(std::vector<std::string> words) {
        std::vector<char*> argv;
        for (auto& w : words) argv.push_back(w.data());
        int code = -1;
        try {
            const hep::cli::Args args(static_cast<int>(argv.size()), argv.data(), 1);
            hep::cli::ServeHooks hooks;
            hooks.ready = [this](int port) { announce(port); };
            code = hep::cli::runServe(args, hooks);
        } catch (const std::exception& e) {
            std::cerr << "hephaestus: server failed: " << e.what() << "\n";
        }
        announce(-1); // no-op if the port was already announced
        if (code != hep::cli::kExitOk) std::cerr << "hephaestus: server stopped with code " << code << "\n";
        // The engine is gone (signal, failure): the window has nothing left to show.
        choc::messageloop::postMessage([] { choc::messageloop::stop(); });
    }
    void announce(int port) {
        if (!announced_.exchange(true)) promise_.set_value(port);
    }

    std::promise<int> promise_;
    std::future<int> port_ = promise_.get_future();
    std::atomic<bool> announced_{false};
    std::thread thread_;
};

// Quit from the menu, Cmd-Q or the Dock ends the process through exit(): stop
// the server there too, so the stream stops and the device gets its settings back.
std::atomic<Server*> g_server{nullptr};
void stopServerAtExit() {
    if (Server* s = g_server.exchange(nullptr)) s->stop();
}

choc::ui::WebView::Options webViewOptions(const fs::path& ui, int port, const std::string& token, const std::string& page) {
    choc::ui::WebView::Options options;
#if defined(_WIN32)
    options.customSchemeURI = std::string(hep::control::kAppOriginWindows) + "/";
#else
    options.customSchemeURI = std::string(hep::control::kAppOriginMac) + "/";
#endif
    options.acceptsFirstMouseClick = true;
    options.fetchResource = [ui, port, token, page](const std::string& path) -> std::optional<choc::ui::WebView::Options::Resource> {
        if (path == "/" || path.empty()) return choc::ui::WebView::Options::Resource(hep::desktop::startPage(port, token, page), "text/html");
        const auto file = hep::desktop::resourceFile(ui, path);
        if (!file || !fs::is_regular_file(*file)) return std::nullopt;
        return choc::ui::WebView::Options::Resource(readFile(*file), hep::desktop::mimeType(*file));
    };
    return options;
}

} // namespace

int main() {
    const auto edition = hep::desktop::editionInfo(kEdition);
    const fs::path resources = resourcesDirectory();
    const fs::path graph = resources / "graphs" / edition.startGraph;
    if (!fs::exists(graph) || !fs::is_directory(resources / "ui")) {
        std::cerr << "hephaestus: missing resources in " << resources.string() << "\n";
        return 1;
    }
    const std::string token = hep::control::generateSessionToken();
    Server server(graph, token, edition);
    g_server = &server;
    std::atexit(stopServerAtExit);
    const int port = server.waitForPort();
    if (port <= 0) {
        std::cerr << "hephaestus: the engine did not start\n";
        stopServerAtExit();
        return 1;
    }

    choc::ui::setWindowsDPIAwareness();
    choc::messageloop::initialise();
    // Once the loop runs: the app finishes launching first and would replace an earlier menu.
    choc::messageloop::postMessage([] { hep::desktop::installMenuBar(); });
    choc::ui::DesktopWindow window({100, 100, kWindowWidth, kWindowHeight});
    window.setWindowTitle(edition.windowTitle);
    window.setResizable(true);
    window.setMinimumSize(kMinWidth, kMinHeight);
    window.centreWithSize(kWindowWidth, kWindowHeight);
    window.windowClosed = [] { choc::messageloop::stop(); };

    choc::ui::WebView view(webViewOptions(resources / "ui", port, token, edition.page));
    window.setContent(view.getViewHandle());
    window.setVisible(true);
    window.toFront();
    choc::messageloop::run();

    stopServerAtExit(); // stream stopped, device restored, before the process exits
    return 0;
}
