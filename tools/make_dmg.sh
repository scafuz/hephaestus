#!/usr/bin/env bash
# Signs a desktop app (Hephaestus.app or "Hephaestus LIVE.app") and packs it
# into a drag-to-Applications .dmg named after it.
#
#   tools/make_dmg.sh [path/to/Hephaestus.app] [out-dir]
#
# Signing: ad-hoc (free; testers confirm the first launch in System Settings →
# Privacy & Security → Open Anyway) unless HEP_SIGN_IDENTITY names a
# "Developer ID Application" certificate in the keychain (ADR-0004).
# HEP_DMG_VERSION overrides the version in the file name (e.g. 0.1.0-alpha.1).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP="${1:-$ROOT/build/macos-arm64-release/apps/desktop/Hephaestus.app}"
OUT="${2:-$ROOT/build/dist}"
IDENTITY="${HEP_SIGN_IDENTITY:--}"
ENTITLEMENTS="$ROOT/apps/desktop/macos/entitlements.plist"

if [[ ! -d "$APP" ]]; then
    echo "No app at $APP: build it first (cmake --build --preset macos-arm64-release)" >&2
    exit 1
fi
VERSION="${HEP_DMG_VERSION:-$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")}"
NAME="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleName' "$APP/Contents/Info.plist")"
EXE="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist")"
ARCHS="$(lipo -archs "$APP/Contents/MacOS/$EXE")"
case "$ARCHS" in
    *arm64*x86_64* | *x86_64*arm64*) ARCH=universal ;;
    *) ARCH="${ARCHS// /-}" ;;
esac
DMG="$OUT/${NAME// /-}-$VERSION-macos-$ARCH.dmg"

if [[ "$IDENTITY" == "-" ]]; then
    echo "Signing (ad-hoc)..."
    TIMESTAMP=(--timestamp=none)
else
    echo "Signing ($IDENTITY)..."
    TIMESTAMP=(--timestamp) # required by notarization
fi
codesign --force --options runtime "${TIMESTAMP[@]}" --entitlements "$ENTITLEMENTS" --sign "$IDENTITY" "$APP"
codesign --verify --strict "$APP"

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
mkdir -p "$OUT"
rm -f "$DMG"
hdiutil create -quiet -volname "$NAME $VERSION" -srcfolder "$STAGE" -fs HFS+ -format UDZO "$DMG"
echo "$DMG"
