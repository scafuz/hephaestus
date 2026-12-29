include(GoogleTest)

add_executable(hep_tests
    unit/alloc_guard.cpp
    unit/test_dsp.cpp
    unit/test_spsc_queue.cpp
    unit/test_nodes.cpp
    unit/test_graph_compiler.cpp
    unit/test_assets.cpp
    unit/test_ir_node.cpp
    unit/test_nam_node.cpp
    unit/test_asset_store.cpp
    unit/test_engine.cpp
    unit/test_bypass.cpp
    unit/test_midi_parser.cpp
    unit/test_midi_mapper.cpp
    unit/test_midi_json.cpp
    unit/test_rig_store.cpp
    unit/test_midi_service.cpp
    unit/test_audio_memory.cpp
    unit/test_midi_protocol.cpp
    unit/test_midi_io.cpp
    unit/test_graph_json.cpp
    unit/test_offline.cpp
    unit/test_device_selection.cpp
    unit/test_io_profile.cpp
    unit/test_port_router.cpp
    unit/test_device_json.cpp
    unit/test_descriptors.cpp
    unit/test_sample_rates.cpp
    unit/test_audio_host.cpp
    unit/test_comp.cpp
    unit/test_gate.cpp
    unit/test_tuner.cpp
    unit/test_synth.cpp
    unit/test_block_presets.cpp
    unit/test_pitch.cpp
    unit/test_autotune.cpp
    unit/test_sidechain.cpp
    unit/test_console.cpp
    unit/test_feedback.cpp
    unit/test_geq.cpp
    unit/test_rotary.cpp
    unit/test_tremolo.cpp
    unit/test_vocoder.cpp
    unit/test_phaser.cpp
    unit/test_flanger.cpp
    unit/test_stereo.cpp
    unit/test_chorus.cpp
    unit/test_wah.cpp
    unit/test_eq.cpp
    unit/test_limiter.cpp
    unit/test_loop_player.cpp
    unit/test_telemetry.cpp
    unit/test_protocol.cpp
    unit/test_delay.cpp
    unit/test_reverb.cpp
    unit/test_convolver.cpp
    unit/test_impulse.cpp
    unit/test_amp.cpp
    unit/test_preamp.cpp
    unit/test_nam.cpp
    unit/test_routing_nodes.cpp
    unit/test_audio_systems.cpp
    unit/test_desktop_resources.cpp
    unit/test_user_dirs.cpp
    unit/test_sample_format.cpp
    unit/test_capture_fifo.cpp
    unit/test_asio_logic.cpp
    unit/test_plugin_buses.cpp
    unit/test_plugin_editor_bridge.cpp
    unit/test_plugin_engine.cpp
    unit/test_plugin_macros.cpp
    unit/test_alsa_duplex.cpp
    unit/test_lan_access.cpp
    unit/test_unit_profile.cpp
    unit/test_netaudio_wire.cpp
    unit/test_netaudio_insert.cpp
)
target_link_libraries(hep_tests PRIVATE
    hep::engine hep::audio hep::audio_systems hep::asio_logic hep::alsa_logic hep::netaudio hep::desktop_support hep::midi hep::midi_io hep::control hep::plugin_core hep::offline hep::dsp_nam hep_nam_core nlohmann_json::nlohmann_json
    GTest::gtest_main hep::compile_options)
# GCC 13 at -O3 reports null dereferences inside inlined GoogleTest and
# libstdc++ stream code (false positives); the product code keeps the warning.
# Linked after hep::compile_options so the flag comes after -Wnull-dereference.
add_library(hep_tests_gcc_quirks INTERFACE)
target_compile_options(hep_tests_gcc_quirks INTERFACE $<$<CXX_COMPILER_ID:GNU>:-Wno-null-dereference>)
target_link_libraries(hep_tests PRIVATE hep_tests_gcc_quirks)
target_compile_definitions(hep_tests PRIVATE
    HEP_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/tmp"
    HEP_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tmp")

if(TARGET hep_plugin_editor)
    target_sources(hep_tests PRIVATE unit/test_plugin_editor_server.cpp)
    target_link_libraries(hep_tests PRIVATE hep::plugin_editor)
endif()

gtest_discover_tests(hep_tests DISCOVERY_MODE PRE_TEST)

if(TARGET hep_ws)
    target_sources(hep_tests PRIVATE unit/test_lan_server.cpp)
    target_link_libraries(hep_tests PRIVATE hep::ws)
endif()
