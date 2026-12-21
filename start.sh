#!/usr/bin/env bash
# Avvia Hephaestus: compila se serve, lancia il motore audio e apre la console nel browser.
#
#   ./start.sh                         catena guitar-rig sull'interfaccia audio
#   ./start.sh guitar-clean-ambient    un altro preset in configs/graphs/
#   ./start.sh guitar-rig --play       senza interfaccia: suona un riff in loop su cuffie/altoparlanti
#   ./start.sh guitar-rig --play mio.wav   ...oppure un tuo file WAV (meglio se chitarra DI, senza effetti)
#   ./start.sh guitar-rig --sim        audio simulato e muto, solo per la UI
#
# Ctrl-C per fermare.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
PRESET="${1:-guitar-rig}"
MODE="${2:-}"
PORT=8787
CLI="$ROOT/build/macos-arm64-release/apps/dsp-cli/dsp-cli"
GRAPH="$ROOT/configs/graphs/$PRESET.json"

if [[ ! -f "$GRAPH" ]]; then
    echo "Preset '$PRESET' non trovato. Disponibili:" >&2
    ls "$ROOT/configs/graphs" | sed 's/\.json$//; s/^/  /' >&2
    exit 1
fi

if [[ ! -x "$CLI" ]]; then
    echo "Prima compilazione (qualche minuto)..."
    (cd "$ROOT" && cmake --preset macos-arm64-release >/dev/null && cmake --build --preset macos-arm64-release)
fi

# Stable token (kept in build/, readable only by you): a console tab left open
# reconnects by itself after a restart instead of staying "disconnesso".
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
        FILE="${3:-$ROOT/demo/di-riff.wav}"
        if [[ ! -f "$FILE" && "$FILE" == "$ROOT/demo/di-riff.wav" ]]; then
            mkdir -p "$ROOT/demo" && python3 "$ROOT/tools/make_di_riff.py" "$FILE"
        fi
        if [[ ! -f "$FILE" ]]; then
            echo "File '$FILE' non trovato." >&2
            exit 1
        fi
        echo "Attenzione al volume: parte subito il loop sull'uscita audio predefinita del Mac."
        EXTRA=(--play "$FILE")
        ;;
    "") ;;
    *) echo "Opzione sconosciuta '$MODE' (usa --play o --sim)" >&2; exit 1 ;;
esac

"$CLI" serve "$GRAPH" --port "$PORT" --token "$TOKEN" ${EXTRA[@]+"${EXTRA[@]}"} &
PID=$!
trap 'kill -INT $PID 2>/dev/null; wait $PID 2>/dev/null' INT TERM EXIT

sleep 1
if ! kill -0 "$PID" 2>/dev/null; then
    echo >&2
    echo "Il motore non è partito (vedi sopra). Interfaccia audio collegata?" >&2
    echo "Senza interfaccia, per sentire la catena su cuffie/altoparlanti:  ./start.sh $PRESET --play" >&2
    exit 1
fi

# `open` drops the ?query of file:// URLs, so open a small page that carries
# the token and redirects to the editor (kept in build/, readable only by you).
# HEP_UI=dev opens the bare developer console instead.
UI_PAGE="ui/editor/index.html"
[[ "${HEP_UI:-}" == "dev" ]] && UI_PAGE="ui/dev/index.html"
CONSOLE_URL="file://${ROOT// /%20}/$UI_PAGE?ws=127.0.0.1:$PORT&token=$TOKEN"
LAUNCHER="$ROOT/build/console.html"
(umask 077 && printf '<!DOCTYPE html><meta charset="utf-8"><title>Hephaestus</title><script>location.replace(%s)</script>\n' \
    "\"$CONSOLE_URL\"" > "$LAUNCHER")
open "$LAUNCHER"
echo "Editor aperto nel browser. Lascia aperta questa finestra del Terminale: Ctrl-C per fermare."
wait "$PID"
