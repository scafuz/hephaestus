# Linux arm64 build environment, the same toolchain as the Pi 5 (Ubuntu 24.04,
# GCC 13, libasound 1.2). Used by tools/linux_build.sh to build and test the
# Linux targets (ALSA backend, daemon) on a Mac without pushing to CI.
FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build git ca-certificates pkg-config python3 \
        libasound2-dev alsa-utils \
    && rm -rf /var/lib/apt/lists/*
