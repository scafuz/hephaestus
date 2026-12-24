# hep_coreaudio — macOS CoreAudio HAL backend (device enumeration + full-duplex IOProc).
add_library(hep_coreaudio STATIC
    src/devices.cpp
    src/hal_stream.cpp
    src/paired_device.cpp
    src/system.cpp
)
add_library(hep::coreaudio ALIAS hep_coreaudio)
target_include_directories(hep_coreaudio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_coreaudio
    PUBLIC hep::audio
    PRIVATE "-framework CoreAudio" "-framework CoreFoundation" hep::compile_options)
