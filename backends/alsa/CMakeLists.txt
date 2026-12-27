# ALSA backend (Linux: Raspberry Pi, Radxa; ADR-0006 P1). The duplex loop builds
# everywhere and is tested with a fake PCM; the snd_pcm adapter, the device list
# and the stream thread need libasound (find_package(ALSA)).

add_library(hep_alsa_logic STATIC src/duplex.cpp)
add_library(hep::alsa_logic ALIAS hep_alsa_logic)
target_include_directories(hep_alsa_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(hep_alsa_logic PUBLIC hep::audio PRIVATE hep::compile_options)
