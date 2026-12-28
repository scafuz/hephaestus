// Development only (macOS): the plugin's window, with its in-process link to the
// engine, in a desktop window without a DAW. Prints the page's errors and, after
// a few seconds, what the page shows; then quits. Usage: plugin-window-dev <ui dir> <graph.json>
#include "plugin_view.hpp"

#include "hep/plugin/editor_bridge.hpp"
#include "hep/plugin/local_engine.hpp"

#include "choc/gui/choc_DesktopWindow.h"
#include "choc/gui/choc_MessageLoop.h"

#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: plugin-window-dev <ui dir> <graph.json>\n";
        return 2;
    }
    std::ifstream in(argv[2], std::ios::binary);
    hep::plugin::LocalEngineOptions options;
    options.initialGraphJson.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    options.inputs = options.outputs = hep::plugin::kMaxPluginChannels;
    hep::plugin::LocalEngine engine(options);
    if (!engine.activate(48000.0, 128).ok) return 1;

    choc::messageloop::initialise();
    choc::ui::DesktopWindow window({100, 100, 1200, 760});
    std::unique_ptr<hep::plugin::EditorBridge> bridge;
    hep::plugin::PluginView::Link link;
    link.onOpen = [&] { std::cout << "page opened the link\n"; if (bridge) bridge->open(); };
    link.onMessage = [&](std::string m) { if (bridge) bridge->receive(std::move(m)); };
    link.onLog = [](const std::string& text) { std::cout << "page: " << text << "\n"; };
    hep::plugin::PluginView view(argv[1], std::move(link));
    bridge = std::make_unique<hep::plugin::EditorBridge>(engine, [&view](std::vector<std::string> m) { view.deliver(std::move(m)); });
    bridge->start();
    window.setContent(view.nativeView());
    window.setWindowTitle("plugin-window-dev");
    window.toFront();
    choc::messageloop::Timer timer(6000, [&] {
        view.evaluate("location.pathname + ' | ' + document.body.innerText.slice(0, 300).replace(/\\n+/g, ' | ')",
                      [](const std::string& error, const std::string& json) {
                          std::cout << (error.empty() ? json : "error: " + error) << "\n";
                          choc::messageloop::stop();
                      });
        return false;
    });
    choc::messageloop::run();
    bridge->stop();
    return 0;
}
