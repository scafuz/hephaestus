# ADR-0004 — Desktop app for macOS and Windows: native shell, audio backends, signed releases

- **Status:** Accepted
- **Date:** 2026-12-24
- **Requirements:** spec §3 (hosts), §6 (latency); [engine-analysis.md](../architecture/engine-analysis.md) §4
- **Depends on:** [ADR-0001](0001-language-and-libraries.md) (choc), [ADR-0002](0002-device-discovery-logical-ports.md) (device discovery and logical ports)

## Context

Today Hephaestus runs as `dsp-cli serve` plus the editor opened in a browser (`start.sh`): fine for development, not for musicians. The first alpha goes to players, not developers, so it must install like any music app: download, double-click, play. It must run on macOS and on Windows, with the USB audio interfaces players own; on Windows that means the vendor's ASIO driver.

## Decision

### One app, the same engine and editor

- New executable `hephaestus-app`: the engine, the WebSocket server (loopback only, random token per launch) and a native window showing the editor. Protocol and UI are unchanged.
- The window is a system WebView through **choc** (`choc::ui::WebView`, ISC, already chosen in ADR-0001): WKWebView on macOS, WebView2 on Windows (part of Windows 10/11). No Electron, no Tauri.
- The editor files are embedded in the executable and served to the WebView from memory.
- Per-OS data folders: `~/Library/Application Support/Hephaestus` on macOS, `%APPDATA%\Hephaestus` on Windows. The factory cabinets are installed on first launch.
- An About window carries the license (PolyForm Noncommercial) and the third-party notices.

### Audio: one interface, one backend per system

- `AudioBackend` interface: enumerate devices, open a stream with a channel map, report status and failures. The device selector and the protocol sit on top of it and stay platform-neutral; the device list gains a `driver` field.
- **macOS:** the existing CoreAudio backend moves behind the interface, behaviour unchanged.
- **Windows:** **ASIO** (the vendor drivers of USB interfaces, lowest latency) and **WASAPI** (any device, shared or exclusive mode). The selector shows the driver type on Windows. ASIO uses the Steinberg ASIO SDK under Steinberg's proprietary license (the GPL-3 option is incompatible with our license); the SDK is fetched at build time, not committed.
- Windows port: MSVC flags next to the Clang/GCC ones, x86 flush-to-zero in `denormals.hpp`, CMake presets `windows-x64-release` and `macos-universal-release` (Apple Silicon and Intel in one app).

### Signed from the first alpha

- **macOS:** Apple Developer Program, *Developer ID Application* certificate, hardened runtime, notarization and stapling in CI; `NSMicrophoneUsageDescription` and the audio-input entitlement. Delivered as a `.dmg`.
- **Windows:** code-signing certificate for an individual (cloud or token based, as CAs now require), signing the app and the installer; installer built with Inno Setup. SmartScreen reputation still builds up over downloads, signed or not.
- Certificates live only in GitHub Actions secrets, never in the repository.

### Releases

- A tag `vX.Y.Z-alpha.N` triggers a GitHub Actions workflow on macOS and Windows runners: build, all tests, sign, package, and a GitHub Release marked *pre-release* with the `.dmg`, the Windows installer and the release notes.
- The source repository stays private; installers are published to a separate public repository (`hephaestus-releases`) so players can download them without a GitHub account.

## Phases

1. `AudioBackend` interface; CoreAudio behind it, behaviour and tests unchanged.
2. Windows build (MSVC) with WASAPI and ASIO; CI on both systems running every test.
3. `hephaestus-app`: choc WebView, embedded editor, data folders, microphone permission.
4. Packaging, signing, notarization, release workflow.
5. After the alpha: auto-update (Sparkle on macOS, WinSparkle on Windows), crash reports.

## Consequences

- The engine and the editor have a single code path on every host; the app is a thin shell.
- Two paid accounts are needed before the first public download: Apple Developer Program and a Windows code-signing certificate; the Steinberg ASIO license agreement must be signed.
- Windows joins CI: platform-specific code must stay behind `AudioBackend` or small, tested helpers.
