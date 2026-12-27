#!/usr/bin/env bash
# Builds and tests the linux-arm64-release preset in a container (Docker or
# compatible), from the repository mounted at /src. On Apple Silicon the
# container is native arm64, the Pi 5's architecture.
#
#   tools/linux_build.sh            configure, build, run the tests
#   tools/linux_build.sh --shell    a shell in the build environment
#
# Note: a folder shared from macOS does not enforce read-only permissions, so
# AssetStore.ErrorsDoNotRevealPaths fails here and passes on a real Linux disk.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
image="hephaestus-linux-dev"

docker build -q -t "$image" -f "$root/tools/docker/linux-dev.Dockerfile" "$root/tools/docker" >/dev/null
run=(docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$root":/src -w /src)

if [[ "${1:-}" == "--shell" ]]; then
    exec "${run[@]}" -it "$image" bash
fi

exec "${run[@]}" "$image" bash -c '
    cmake --preset linux-arm64-release &&
    cmake --build --preset linux-arm64-release &&
    ctest --preset linux-arm64-release'
