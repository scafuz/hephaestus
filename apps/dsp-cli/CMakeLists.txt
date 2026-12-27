# hep_ws — the loopback WebSocket transport of the UI protocol, shared by the
# server, the desktop apps and the plugin window.
add_library(hep_ws STATIC ws_server.cpp lan_gate.cpp machine_facts.cpp)
add_library(hep::ws ALIAS hep_ws)
target_include_directories(hep_ws PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hep_ws PUBLIC hep::control ixwebsocket::ixwebsocket PRIVATE hep::compile_options)

# hep_cli — the commands and the protocol server, shared by dsp-cli and the desktop app.
add_library(hep_cli STATIC
    cli_args.cpp
    commands.cpp
    bench.cpp
    live.cpp
    serve.cpp
    serve_host.cpp
    cli_support.cpp
    sim_driver.cpp
    asset_cmd.cpp
)
add_library(hep::cli ALIAS hep_cli)
target_include_directories(hep_cli PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hep_cli
    PUBLIC hep::engine hep::audio hep::audio_systems hep::control hep::midi_io hep::offline
           nlohmann_json::nlohmann_json hep::ws
    PRIVATE hep::compile_options)

add_executable(dsp-cli main.cpp)
if(WIN32) # UTF-8 code page for file names with accents
    target_sources(dsp-cli PRIVATE "${PROJECT_SOURCE_DIR}/apps/desktop/windows/hephaestus.manifest")
endif()
target_link_libraries(dsp-cli PRIVATE hep::cli hep::compile_options)

