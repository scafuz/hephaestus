# Installing the Hephaestus alpha

The alpha builds are free and not yet signed with a paid certificate (see [ADR-0004](adr/0004-desktop-app-macos-windows.md)).
Your system will warn you once, the first time you open the app. This page shows how to get past that warning.

Download the latest installer from [Releases](https://github.com/scafuz/hephaestus/releases).

## macOS

Works on Apple Silicon and Intel Macs, macOS 13 Ventura or later.

1. Open the downloaded `Hephaestus-….dmg` and drag **Hephaestus** onto **Applications**.
2. Open **Hephaestus** from Applications. macOS says it *"cannot verify that Hephaestus is free of malware"*, or that it *"was not opened"*. Click **Done** (or **OK**). Do **not** click *Move to Trash*.
3. Open **System Settings → Privacy & Security**, scroll down to **Security**: next to *"Hephaestus was blocked…"* click **Open Anyway**, then confirm with your password or Touch ID.
4. Hephaestus opens. From now on it starts normally, like any other app.
5. Allow the **microphone** when macOS asks: this is how the app hears the guitar or bass coming from your audio interface. Nothing is recorded or sent anywhere.

If you clicked *Don't Allow* by mistake: **System Settings → Privacy & Security → Microphone**, turn on **Hephaestus**, then reopen the app.

After installing a new alpha, macOS may ask for the steps above and the microphone permission again.

### First sound

1. Connect your audio interface before opening Hephaestus.
2. Click **AUDIO** at the top, choose your interface, its input (guitar) and outputs (monitors or headphones).
3. Start with the volume low: pick a rig with **RIG** and play.

Without an interface the app runs in **simulation**: everything works, but no sound comes in or out.

## Windows

Works on Windows 10 (version 1809 or later) and Windows 11, 64-bit.

1. Run the downloaded `Hephaestus-…-windows-x64-setup.exe`.
2. Windows SmartScreen says *"Windows protected your PC"*. Click **More info**, then **Run anyway**.
3. Follow the installer. It needs no administrator rights and installs for your user only.
4. Open **Hephaestus** from the Start menu.
5. Check that Windows lets desktop apps use the microphone: **Settings → Privacy & security → Microphone**, turn on **Microphone access** and **Let desktop apps access your microphone**. This is how the app hears your instrument; nothing is recorded or sent anywhere.

### Audio drivers

- **ASIO** (the driver from your interface's maker, e.g. installed with its control software) gives the lowest latency. Pick the device marked ASIO in **AUDIO**.
- **WASAPI** works with every device, including built-in sound. Hephaestus uses it in exclusive mode, so other programs go quiet on that device while it plays. If Hephaestus says exclusive mode is off: **Control Panel → Sound**, the device's **Properties → Advanced**, tick **Allow applications to take exclusive control of this device**.
- With WASAPI, the input and the output are separate devices: choose your interface for both.

An alpha build may ship without ASIO while its license is being finalised; the release notes say so.

## Plugin

The RIG as a plugin in your DAW (GarageBand, Logic, Reaper, Ableton Live, Cubase, Bitwig…), from the `Hephaestus-plugin-….zip` in [Releases](https://github.com/scafuz/hephaestus/releases). The DAW owns the audio interface: the plugin needs no audio setup of its own.

**macOS** (Apple Silicon): unzip, then copy each bundle into its folder (Finder: **Go → Go to Folder…**):

| File | Folder |
|---|---|
| `Hephaestus.component` (AU: GarageBand, Logic) | `~/Library/Audio/Plug-Ins/Components` |
| `Hephaestus.vst3` | `~/Library/Audio/Plug-Ins/VST3` |
| `Hephaestus.clap` | `~/Library/Audio/Plug-Ins/CLAP` |

The plugin is not signed yet, so macOS blocks a downloaded copy. Once, in Terminal:

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Hephaestus.component ~/Library/Audio/Plug-Ins/VST3/Hephaestus.vst3 ~/Library/Audio/Plug-Ins/CLAP/Hephaestus.clap
```

Then restart the DAW. In GarageBand: a track's **Plug-ins → Audio Units → Hephaestus**.

**Windows**: unzip, then copy the `Hephaestus.vst3` folder (from `VST3`) into `C:\Program Files\Common Files\VST3`, and the contents of the `CLAP` folder (`Hephaestus.clap` **with the `Resources` folder next to it**) into `C:\Program Files\Common Files\CLAP` (both need administrator rights). Rescan the plugins in the DAW.

The plugin has four stereo inputs and outputs: the main one is the track; the others let a rig take more cables or send its outputs to other tracks ([plugin guide](plugin.md)).

## Uninstall

- **macOS:** drag **Hephaestus** from Applications to the Trash. Your presets, rigs and imported cabinets stay in `~/Library/Application Support/Hephaestus`; delete that folder too to remove everything.
- **Windows:** **Settings → Apps → Installed apps → Hephaestus → Uninstall**. Your files stay in `%APPDATA%\Hephaestus`; delete that folder too to remove everything.
