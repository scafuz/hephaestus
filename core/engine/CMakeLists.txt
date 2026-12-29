# hep_engine — nodes, graph compiler, real-time engine. No host/framework dependencies.
add_library(hep_engine STATIC
    src/compiled_graph.cpp
    src/graph_compiler.cpp
    src/engine.cpp
    src/node_registry.cpp
    src/asset.cpp
    src/node_descriptor.cpp
    src/sidechain.cpp
    src/telemetry.cpp
    src/nodes/gain_node.cpp
    src/nodes/pan_node.cpp
    src/nodes/split_node.cpp
    src/nodes/mix_node.cpp
    src/nodes/drive_node.cpp
    src/nodes/amp_node.cpp
    src/nodes/preamp_node.cpp
    src/nodes/dual_mono_node.cpp
    src/nodes/cabsim_node.cpp
    src/nodes/ir_node.cpp
    src/nodes/nam_node.cpp
    src/nodes/delay_node.cpp
    src/nodes/reverb_node.cpp
    src/nodes/comp_node.cpp
    src/nodes/gate_node.cpp
    src/nodes/tuner_node.cpp
    src/nodes/synth_node.cpp
    src/nodes/synth_descriptor.cpp
    src/nodes/pitch_node.cpp
    src/nodes/autotune_node.cpp
    src/nodes/rotary_node.cpp
    src/nodes/tremolo_node.cpp
    src/nodes/vocoder_node.cpp
    src/nodes/phaser_node.cpp
    src/nodes/flanger_node.cpp
    src/nodes/chorus_node.cpp
    src/nodes/wah_node.cpp
    src/nodes/eq_node.cpp
    src/nodes/bus_node.cpp
    src/nodes/console_sections.cpp
    src/nodes/feedback_node.cpp
    src/nodes/matrix_node.cpp
    src/nodes/strip_node.cpp
    src/nodes/geq_node.cpp
    src/nodes/limiter_node.cpp
)
add_library(hep::engine ALIAS hep_engine)
target_include_directories(hep_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_engine PUBLIC hep::dsp hep::dsp_nam PRIVATE hep::compile_options)
target_compile_features(hep_engine PUBLIC cxx_std_20)
