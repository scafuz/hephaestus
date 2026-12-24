# ADR-0004 — Desktop app for macOS and Windows: native shell, audio backends, releases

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
- The editor files ship next to the executable (`Contents/Resources/ui` in the `.app`, `ui\` beside the `.exe`) and reach the WebView through a custom scheme served by the app (`hephaestus://app` on macOS, `https://hephaestus.localhost` on Windows), never from disk URLs; only files inside that folder are served. The server accepts exactly these two page origins besides the local ones.
- Per-OS data folders: `~/Library/Application Support/Hephaestus` on macOS, `%APPDATA%\Hephaestus` on Windows. The factory cabinets are installed on first launch.
- An About window carries the license (PolyForm Noncommercial) and the third-party notices.

### Audio: one interface, one backend per system

- `AudioBackend` interface: enumerate devices, open a stream with a channel map, report status and failures. The device selector and the protocol sit on top of it and stay platform-neutral; the device list gains a `driver` field.
- **macOS:** the existing CoreAudio backend moves behind the interface, behaviour unchanged.
- **Windows:** **ASIO** (the vendor drivers of USB interfaces, lowest latency) and **WASAPI** (any device, shared or exclusive mode). The selector shows the driver type on Windows. ASIO uses the Steinberg ASIO SDK under Steinberg's proprietary license (the GPL-3 option is incompatible with our license); the SDK is fetched at build time, not committed.
- Windows port: MSVC flags next to the Clang/GCC ones, x86 flush-to-zero in `denormals.hpp`, CMake presets `windows-x64-release` and `macos-universal-release` (Apple Silicon and Intel in one app).

### Signing: none paid for the alpha

- A self-signed certificate is not trusted by either system, so it changes nothing for the user; the alpha ships without paid certificates.
- **macOS:** the app is ad-hoc signed (free, required on Apple Silicon), with the hardened runtime, `NSMicrophoneUsageDescription` and the audio-input entitlement. Gatekeeper blocks the first launch: the tester opens *System Settings → Privacy & Security → Open Anyway* once. Without a stable signing identity macOS may ask again for the microphone permission after an update. Delivered as a `.dmg`.
- **Windows:** unsigned installer (Inno Setup). SmartScreen shows "Windows protected your PC": the tester clicks *More info → Run anyway*.
- Every release links an install page with screenshots of these steps.
- The release workflow already has the signing and notarization steps, skipped while the secrets are absent: adding an Apple *Developer ID* (with notarization) and a Windows code-signing certificate later needs no other change. Certificates live only in GitHub Actions secrets, never in the repository.

### Releases

- A tag `vX.Y.Z-alpha.N` triggers a GitHub Actions workflow on macOS and Windows runners: build, all tests, sign, package, and a GitHub Release marked *pre-release* with the `.dmg`, the Windows installer and the release notes.
- The source repository is public, so installers are published in its own GitHub Releases (`scafuz/hephaestus`): players download them without a GitHub account, and no second repository is needed. (An earlier version of this ADR planned a separate `hephaestus-releases` repository while the source was private.)

## Phases

1. `AudioBackend` interface; CoreAudio behind it, behaviour and tests unchanged.
2. Windows build (MSVC) with WASAPI and ASIO; CI on both systems running every test. Done in code and CI (`backends/wasapi`, `backends/asio`, preset `windows-x64-release`); waiting for a test on real hardware. WASAPI runs exclusive and event-driven, a capture and a render endpoint paired with a drift-absorbing fifo; ASIO runs on a dedicated STA thread, one driver at a time. The device list carries every system with `driverName` and `pairable`.
3. `hephaestus-app`: choc WebView, editor served from the app's resources, data folders, microphone permission. macOS done: `Hephaestus.app` (presets `macos-arm64-release`, `macos-universal-release`) and `tools/make_dmg.sh` (ad-hoc signature, `.dmg`).
4. Packaging and release workflow, with the signing steps ready but off; the install page for testers. Done: `.github/workflows/release.yml` (dmg + Inno Setup installer in one GitHub Release), `docs/install.md`. The Windows installer includes ASIO only once the repository variable `ASIO_LICENSED` is `true`, after Steinberg countersigns the license agreement.
5. After the alpha: paid signing and notarization, auto-update (Sparkle on macOS, WinSparkle on Windows), crash reports.

## Consequences

- The engine and the editor have a single code path on every host; the app is a thin shell.
- The alpha costs nothing; testers go through one system warning on first launch. Signing (Apple Developer Program, Windows code-signing certificate) is a later, budgeted step. The Steinberg ASIO license agreement (free) must be signed before the first Windows build is shared.
- Windows joins CI: platform-specific code must stay behind `AudioBackend` or small, tested helpers.
