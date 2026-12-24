# hep_audio — platform-neutral device model: selection, I/O profiles, port routing.
# Shared by every device backend (CoreAudio now, ALSA on the Pi/Radxa).
add_library(hep_audio STATIC
    src/audio_system.cpp
    src/capture_fifo.cpp
    src/device.cpp
    src/io_profile.cpp
    src/port_router.cpp
    src/sample_format.cpp
)
add_library(hep::audio ALIAS hep_audio)
target_include_directories(hep_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_audio PUBLIC hep::engine PRIVATE hep::compile_options)
