# ALSA backend (Linux: Raspberry Pi, Radxa; ADR-0006 P1). The duplex loop builds
# everywhere and is tested with a fake PCM; the snd_pcm adapter, the device list
# and the stream thread need libasound (find_package(ALSA)).

add_library(hep_alsa_logic STATIC src/duplex.cpp)
add_library(hep::alsa_logic ALIAS hep_alsa_logic)
target_include_directories(hep_alsa_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(hep_alsa_logic PUBLIC hep::audio PRIVATE hep::compile_options)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(ALSA)
    find_package(Threads REQUIRED)
    if(ALSA_FOUND)
        add_library(hep_alsa STATIC src/alsa_pcm.cpp src/alsa_devices.cpp src/alsa_system.cpp)
        add_library(hep::alsa ALIAS hep_alsa)
        target_include_directories(hep_alsa PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
        target_link_libraries(hep_alsa PUBLIC hep::audio PRIVATE hep::alsa_logic ALSA::ALSA Threads::Threads hep::compile_options)
    else()
        message(WARNING "ALSA (libasound2-dev) not found: dsp-cli runs the simulation only")
    endif()
endif()
