# Third-party dependencies, pinned by version and SHA-256 (spec §3.1).
# Keep docs/THIRD_PARTY.md in sync when changing anything here.

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# nlohmann/json — MIT — control plane only, never on the audio thread.
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")

# dr_wav (dr_libs) — public domain / MIT-0 — offline WAV I/O.
FetchContent_Declare(dr_wav
    URL https://raw.githubusercontent.com/mackron/dr_libs/dfbebc36e7a17a0f9511798c1bd77d96f0e74413/dr_wav.h
    URL_HASH SHA256=b5e762adf507b1d7ed02bc479475b5520a80522f32fa8e25701c4279e50f5969
    DOWNLOAD_NO_EXTRACT TRUE)

FetchContent_MakeAvailable(nlohmann_json dr_wav)

add_library(hep_dr_wav INTERFACE)
add_library(hep::dr_wav ALIAS hep_dr_wav)
target_include_directories(hep_dr_wav SYSTEM INTERFACE "${dr_wav_SOURCE_DIR}")

if(HEP_BUILD_APPS)
    # IXWebSocket — BSD-3-Clause — UI protocol transport (dsp-cli serve, later dspd).
    # Loopback only: no TLS, no compression.
    FetchContent_Declare(ixwebsocket
        URL https://github.com/machinezone/IXWebSocket/archive/refs/tags/v13.0.0.tar.gz
        URL_HASH SHA256=39620f5b7f85f806e8189cffde9c3ffbb37f8374fccf57d3e5aaced929690ea3
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM)
    set(USE_TLS OFF CACHE BOOL "" FORCE)
    set(USE_ZLIB OFF CACHE BOOL "" FORCE)
    set(IXWEBSOCKET_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(ixwebsocket)
endif()

if(HEP_BUILD_TESTS)
    # GoogleTest — BSD-3-Clause — unit tests.
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
        URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(INSTALL_GTEST OFF CACHE INTERNAL "")
    set(BUILD_GMOCK OFF CACHE INTERNAL "")
    FetchContent_MakeAvailable(googletest)
endif()
