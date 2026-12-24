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

Coming in a later alpha. Windows SmartScreen will show *"Windows protected your PC"*: click **More info → Run anyway**.

## Uninstall

Drag **Hephaestus** from Applications to the Trash. Your presets, rigs and imported cabinets stay in `~/Library/Application Support/Hephaestus`; delete that folder too to remove everything.
