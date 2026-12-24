#include "live_support.hpp"

#include <atomic>
#include <csignal>
#include <iostream>

namespace hep::cli {
namespace {

std::atomic<bool> g_stopRequested{false};
static_assert(std::atomic<bool>::is_always_lock_free, "signal handler needs a lock-free flag");
extern "C" void onSignal(int) { g_stopRequested.store(true); }

} // namespace

void installSignalHandlers() {
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef SIGHUP // not on Windows
    std::signal(SIGHUP, onSignal);
#endif
}

bool stopRequested() { return g_stopRequested.load(); }
void requestStop() { g_stopRequested.store(true); }
void clearStop() { g_stopRequested.store(false); }

void printDiagnostics(const char* title, const std::vector<Diagnostic>& ds) {
    for (const auto& d : ds) {
        std::cerr << title << (d.severity == Diagnostic::Severity::Error ? " error: " : ": ") << d.message << "\n";
    }
}

} // namespace hep::cli
