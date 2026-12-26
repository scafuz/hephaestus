# hep_midi — MIDI 1.0 parser and mappings (spec §7.2). Pure: no device I/O, no allocation in the parser.
add_library(hep_midi STATIC
    src/parser.cpp
    src/mapping.cpp
    src/mapper.cpp
    src/tap_tempo.cpp
)
add_library(hep::midi ALIAS hep_midi)
target_include_directories(hep_midi PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_midi PUBLIC hep::engine PRIVATE hep::compile_options)
