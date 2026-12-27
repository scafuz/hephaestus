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

# PFFFT (marton78 fork) — BSD-like (FFTPACK) — FFT for the partitioned convolver.
# Same FFT on macOS and Linux, so golden outputs match. Tag v1.3.2. Only the float
# sources are compiled, into hep_pffft below: SOURCE_SUBDIR points at a directory
# that does not exist so upstream's CMakeLists (tests, benchmarks) is never added.
FetchContent_Declare(pffft
    URL https://github.com/marton78/pffft/archive/74d3570c5f291814454447888ae6bcc4d986b4e3.tar.gz
    URL_HASH SHA256=93cfdacb4c32e92044ef5361d30a120b8276b4c8091375aefee324a77ed2d068
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR hep-not-a-directory)

# Eigen — MPL-2.0 — linear algebra for NeuralAmpModelerCore. 5.0.1 is the
# release NAM core 0.6.2 pins as its submodule (tested combination).
# Header-only: populated, never added as a subproject (SOURCE_SUBDIR has no CMakeLists).
FetchContent_Declare(eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/5.0.1/eigen-5.0.1.tar.gz
    URL_HASH SHA256=e9c326dc8c05cd1e044c71f30f1b2e34a6161a3b6ecf445d56b53ff1669e3dec
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR hep-headers-only)

# NeuralAmpModelerCore — MIT — NAM inference (A1 and A2 WaveNet). Built by
# core/dsp/nam as hep_nam_core with our own flags; its CMakeLists (tools) is not used.
FetchContent_Declare(nam_core
    URL https://github.com/sdatkinson/NeuralAmpModelerCore/archive/refs/tags/v0.6.2.tar.gz
    URL_HASH SHA256=c5431689c06970f4314d7457558b0de6a399a7a2ec373cd9c41a3a28517ed4af
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR hep-sources-only)

FetchContent_MakeAvailable(nlohmann_json dr_wav pffft eigen nam_core)

# Third-party code keeps its own flags: no project warnings, never -Werror.
add_library(hep_pffft STATIC
    "${pffft_SOURCE_DIR}/src/pffft.c"
    "${pffft_SOURCE_DIR}/src/pffft_common.c")
add_library(hep::pffft ALIAS hep_pffft)
target_include_directories(hep_pffft
    SYSTEM PUBLIC "${pffft_SOURCE_DIR}/include/pffft"
    PRIVATE "${pffft_SOURCE_DIR}/src")
target_compile_definitions(hep_pffft PUBLIC PFFFT_STATIC_DEFINE PRIVATE _USE_MATH_DEFINES)
set_target_properties(hep_pffft PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
target_compile_options(hep_pffft PRIVATE
    $<$<C_COMPILER_ID:Clang,AppleClang,GNU>:-w -fno-fast-math>)
if(HEP_SANITIZE)
    target_compile_options(hep_pffft PRIVATE -fsanitize=address -fno-omit-frame-pointer)
endif()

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

    # choc — ISC — native window and WebView of the desktop app (header-only;
    # upstream's CMakeLists, tests and examples, is never added).
    FetchContent_Declare(choc
        URL https://github.com/Tracktion/choc/archive/80dac825ed75fc0d44dfe5cf79439f7b5344cbb4.tar.gz
        URL_HASH SHA256=559af95102f9f85b56537d9cdda3b33f18a1c8cd00ae0cde960c7f77cba04bd3
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR hep-not-a-directory)
    FetchContent_MakeAvailable(choc)
    add_library(hep_choc INTERFACE)
    add_library(hep::choc ALIAS hep_choc)
    target_include_directories(hep_choc SYSTEM INTERFACE "${choc_SOURCE_DIR}")
endif()

if(HEP_BUILD_PLUGIN)
    # clap-wrapper — MIT — the plugin as CLAP, VST3 and AUv2 from one CLAP code base
    # (ADR-0001). It downloads, at the tags it pins: CLAP (MIT), the VST3 SDK
    # (MIT since 3.8) and the AudioUnitSDK (Apache-2.0). No standalone, no AAX.
    FetchContent_Declare(clap_wrapper
        URL https://github.com/free-audio/clap-wrapper/archive/refs/tags/v0.18.0.tar.gz
        URL_HASH SHA256=24bae598b519129869c530f8e3222e0cc8363382379da0716d3c3b81a3f74216
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM)
    set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES TRUE CACHE BOOL "" FORCE)
    set(CLAP_WRAPPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(clap_wrapper)
endif()

if(WIN32 AND HEP_ASIO)
    # Steinberg ASIO SDK 2.3.5 — proprietary Steinberg ASIO license (not GPL) —
    # ASIO backend. Fetched, never committed or redistributed as source; a
    # distributed build needs the countersigned Steinberg license agreement.
    FetchContent_Declare(asiosdk
        URL https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.5_2026-12-10.zip
        URL_HASH SHA256=ef5c3d2d6ce0ee83adfd90dad9fc1c77a7e0e82e46218312ff610919503d8da6
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR hep-not-a-directory)
    FetchContent_MakeAvailable(asiosdk)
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
