# hep_offline — device-less backend: WAV I/O and deterministic rendering.
add_library(hep_offline STATIC
    src/wav_io.cpp
    src/renderer.cpp
)
add_library(hep::offline ALIAS hep_offline)
target_include_directories(hep_offline PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_offline
    PUBLIC hep::engine
    PRIVATE hep::dr_wav hep::compile_options)
