cmake_minimum_required(VERSION 3.25)

project(hephaestus
    VERSION 0.1.0
    DESCRIPTION "Hephaestus multi-effect DSP engine"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Windows: one C runtime for every target, linked statically. clap-wrapper links its
# libraries statically when nothing is set, so the plugins cannot mix runtimes; the
# apps and plugins then need no Visual C++ redistributable either.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(HEP_BUILD_TESTS "Build unit tests" ON)
option(HEP_BUILD_APPS "Build command line apps" ON)
option(HEP_WERROR "Treat warnings as errors" OFF)
option(HEP_SANITIZE "Build with AddressSanitizer + UBSan" OFF)
# ASIO (Windows) needs the Steinberg ASIO SDK, downloaded at configure time.
# Distributing a build with it needs Steinberg's countersigned license agreement.
option(HEP_ASIO "Build the ASIO backend (Windows)" ON)
# The plugins (CLAP, VST3, AUv2 on macOS; CLAP, VST3 on Windows; ADR-0006 §5). Downloads
# clap-wrapper, which fetches the CLAP, VST3 (MIT) and AudioUnit (Apache-2.0) SDKs at configure time.
if((APPLE OR WIN32) AND HEP_BUILD_APPS)
    set(HEP_PLUGIN_DEFAULT ON)
else()
    set(HEP_PLUGIN_DEFAULT OFF)
endif()
option(HEP_BUILD_PLUGIN "Build the CLAP/VST3/AUv2 plugin" ${HEP_PLUGIN_DEFAULT})
if(APPLE AND HEP_BUILD_PLUGIN)
    enable_language(OBJC OBJCXX) # the wrappers and the plugin window are Objective-C++ in places
endif()
option(HEP_NATIVE_TUNING "Tune for the host CPU (never for golden/reference builds)" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerOptions)
include(Dependencies)

add_subdirectory(core/dsp)
add_subdirectory(core/dsp/nam)
add_subdirectory(core/engine)
add_subdirectory(core/audio)
add_subdirectory(core/midi)
add_subdirectory(core/control)
add_subdirectory(core/netaudio)
add_subdirectory(backends/offline)
if(APPLE)
    add_subdirectory(backends/coreaudio)
elseif(WIN32)
    add_subdirectory(backends/wasapi)
endif()
add_subdirectory(backends/asio)
add_subdirectory(backends/alsa)
add_subdirectory(backends/audio_systems)
add_subdirectory(backends/midi)

if(HEP_BUILD_APPS)
    add_subdirectory(apps/dsp-cli)
    add_subdirectory(apps/desktop)
endif()
add_subdirectory(plugin)

if(HEP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
