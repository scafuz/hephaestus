# hep_plugin_core — the engine as a plugin runs it (ADR-0006 §5): local mode, state,
# latency. No plugin format here: the CLAP entry (plugin/clap) wraps it.
add_library(hep_plugin_core STATIC src/local_engine.cpp src/local_engine_macros.cpp src/editor_bridge.cpp)
add_library(hep::plugin_core ALIAS hep_plugin_core)
target_include_directories(hep_plugin_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_plugin_core
    PUBLIC hep::engine hep::control nlohmann_json::nlohmann_json
    PRIVATE hep::audio hep::compile_options)
