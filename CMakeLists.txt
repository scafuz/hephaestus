cmake_minimum_required(VERSION 3.25)

project(hephaestus
    VERSION 0.1.0
    DESCRIPTION "Hephaestus multi-effect DSP engine"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HEP_BUILD_TESTS "Build unit tests" ON)
option(HEP_BUILD_APPS "Build command line apps" ON)
option(HEP_WERROR "Treat warnings as errors" OFF)
option(HEP_SANITIZE "Build with AddressSanitizer + UBSan" OFF)
# ASIO (Windows) needs the Steinberg ASIO SDK, downloaded at configure time.
# Distributing a build with it needs Steinberg's countersigned license agreement.
option(HEP_ASIO "Build the ASIO backend (Windows)" ON)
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
add_subdirectory(backends/offline)
if(APPLE)
    add_subdirectory(backends/coreaudio)
elseif(WIN32)
    add_subdirectory(backends/wasapi)
endif()
add_subdirectory(backends/asio)
add_subdirectory(backends/audio_systems)
add_subdirectory(backends/midi)

if(HEP_BUILD_APPS)
    add_subdirectory(apps/dsp-cli)
    add_subdirectory(apps/desktop)
endif()

if(HEP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
