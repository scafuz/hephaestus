# hep_control — control plane (JSON documents, catalog). Never runs on the audio thread.
add_library(hep_control STATIC
    src/graph_json.cpp
    src/device_json.cpp
    src/user_dirs.cpp
    src/telemetry_json.cpp
    src/protocol.cpp
    src/protocol_assets.cpp
    src/protocol_audio.cpp
    src/protocol_console.cpp
    src/protocol_presets.cpp
    src/encoding.cpp
    src/json_limits.cpp
    src/asset_decode.cpp
    src/asset_store.cpp
    src/block_presets.cpp
    src/file_util.cpp
    src/asset_categories.cpp
    src/midi_json.cpp
    src/rig_store.cpp
    src/midi_service.cpp
    src/audio_memory.cpp
    src/protocol_midi.cpp
    src/lan_access.cpp
    src/unit_profile.cpp
)
add_library(hep::control ALIAS hep_control)
target_include_directories(hep_control PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_control
    PUBLIC hep::engine hep::audio hep::dsp hep::midi
    PRIVATE nlohmann_json::nlohmann_json hep::offline hep::dsp_nam hep::compile_options)
