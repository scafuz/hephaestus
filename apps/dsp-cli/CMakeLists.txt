add_executable(dsp-cli
    main.cpp
    commands.cpp
    bench.cpp
    live.cpp
    serve.cpp
    serve_host.cpp
    cli_support.cpp
    sim_driver.cpp
    ws_server.cpp
    asset_cmd.cpp
)
target_link_libraries(dsp-cli PRIVATE
    hep::engine hep::audio hep::control hep::offline
    nlohmann_json::nlohmann_json ixwebsocket::ixwebsocket hep::compile_options)
if(APPLE)
    target_link_libraries(dsp-cli PRIVATE hep::coreaudio)
endif()
