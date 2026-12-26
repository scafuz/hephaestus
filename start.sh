#!/usr/bin/env bash
# Starts Hephaestus: builds if needed, runs the audio engine and opens the editor in the browser.
#
#   ./start.sh                         guitar-rig chain on the audio interface
#   ./start.sh guitar-clean-ambient    another preset from configs/graphs/
#   ./start.sh guitar-rig --play       no interface: loops a riff on headphones/speakers
#   ./start.sh guitar-rig --play my.wav    ...or your own WAV file (best a dry DI guitar)
#   ./start.sh guitar-rig --sim        simulated, silent audio: UI only
#   ./start.sh live                    Hephaestus LIVE, the mixing console (its own shows and MIDI settings)
#   ./start.sh live --sim              ...without an audio interface
#
# Ctrl-C to stop.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
PRESET="${1:-guitar-rig}"
MODE="${2:-}"
PORT=8787
CLI="$ROOT/build/macos-arm64-release/apps/dsp-cli/dsp-cli"
GRAPH="$ROOT/configs/graphs/$PRESET.json"
UI_PAGE="ui/editor/index.html"
EDITION=()
if [[ "$PRESET" == "live" ]]; then
    # Like the Hephaestus LIVE app: an empty console, the show library and the LIVE MIDI settings.
    USER_DIR="$HOME/Library/Application Support/Hephaestus"
    GRAPH="$ROOT/configs/graphs/live-start.json"
    UI_PAGE="ui/live/index.html"
    EDITION=(--rigs "$USER_DIR/presets/shows" --midi-settings "$USER_DIR/midi-live.json" --audio-settings "$USER_DIR/audio-live.json")
fi

if [[ ! -f "$GRAPH" ]]; then
    echo "Preset '$PRESET' not found. Available:" >&2
    ls "$ROOT/configs/graphs" | sed 's/\.json$//; s/^/  /' >&2
    exit 1
fi

if [[ ! -x "$CLI" ]]; then
    echo "First build (a few minutes)..."
    (cd "$ROOT" && cmake --preset macos-arm64-release >/dev/null && cmake --build --preset macos-arm64-release)
fi

# Stable token (kept in build/, readable only by you): a console tab left open
# reconnects by itself after a restart instead of staying disconnected.
TOKEN_FILE="$ROOT/build/.console-token"
if [[ ! -s "$TOKEN_FILE" ]]; then
    mkdir -p "$ROOT/build"
    (umask 077 && openssl rand -hex 16 > "$TOKEN_FILE")
fi
TOKEN="$(cat "$TOKEN_FILE")"
EXTRA=()
case "$MODE" in
    --sim) EXTRA=(--sim yes) ;;
    --play)
        [[ "$PRESET" == "live" ]] && { echo "--play is for a rig: use ./start.sh live or ./start.sh live --sim" >&2; exit 1; }
        FILE="${3:-$ROOT/demo/di-riff.wav}"
        if [[ ! -f "$FILE" && "$FILE" == "$ROOT/demo/di-riff.wav" ]]; then
            mkdir -p "$ROOT/demo" && python3 "$ROOT/tools/make_di_riff.py" "$FILE"
        fi
        if [[ ! -f "$FILE" ]]; then
            echo "File '$FILE' not found." >&2
            exit 1
        fi
        echo "Mind the volume: the loop starts right away on the Mac's default audio output."
        EXTRA=(--play "$FILE")
        ;;
    "") ;;
    *) echo "Unknown option '$MODE' (use --play or --sim)" >&2; exit 1 ;;
esac

"$CLI" serve "$GRAPH" --port "$PORT" --token "$TOKEN" ${EXTRA[@]+"${EXTRA[@]}"} ${EDITION[@]+"${EDITION[@]}"} &
PID=$!
trap 'kill -INT $PID 2>/dev/null; wait $PID 2>/dev/null' INT TERM EXIT

sleep 1
if ! kill -0 "$PID" 2>/dev/null; then
    echo >&2
    echo "The engine did not start (see above). Is the audio interface connected?" >&2
    echo "Without an interface, to hear the chain on headphones/speakers:  ./start.sh $PRESET --play" >&2
    exit 1
fi

# `open` drops the ?query of file:// URLs, so open a small page that carries
# the token and redirects to the editor (kept in build/, readable only by you).
# HEP_UI=dev opens the bare developer console instead.
[[ "${HEP_UI:-}" == "dev" ]] && UI_PAGE="ui/dev/index.html"
CONSOLE_URL="file://${ROOT// /%20}/$UI_PAGE?ws=127.0.0.1:$PORT&token=$TOKEN"
LAUNCHER="$ROOT/build/console.html"
(umask 077 && printf '<!DOCTYPE html><meta charset="utf-8"><title>Hephaestus</title><script>location.replace(%s)</script>\n' \
    "\"$CONSOLE_URL\"" > "$LAUNCHER")
open "$LAUNCHER"
echo "Page open in the browser. Keep this Terminal window open: Ctrl-C to stop."
wait "$PID"
