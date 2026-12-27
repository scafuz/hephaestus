# The plugin (ADR-0006 §5). core: the engine in local mode, built everywhere and
# unit-tested; editor: the window's loopback server; clap: CLAP, VST3 and AUv2.
add_subdirectory(core)

if(TARGET hep_ws)
    add_library(hep_plugin_editor STATIC editor/editor_server.cpp)
    add_library(hep::plugin_editor ALIAS hep_plugin_editor)
    target_include_directories(hep_plugin_editor PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/editor")
    target_link_libraries(hep_plugin_editor PUBLIC hep::plugin_core hep::ws PRIVATE hep::compile_options)

    # Development only: the plugin's engine and editor server without a DAW.
    add_executable(plugin-editor-dev editor/editor_dev.cpp)
    target_link_libraries(plugin-editor-dev PRIVATE hep::plugin_editor hep::compile_options)
endif()

if(NOT HEP_BUILD_PLUGIN)
    return()
endif()

# The plugin's code as a static library; make_clapfirst_plugins assembles the CLAP,
# VST3 and AUv2 bundles around it, each with plugin_entry_export.cpp.
add_library(hep_plugin_impl STATIC
    clap/hep_plugin.cpp
    clap/plugin_gui.cpp
    clap/plugin_params.cpp
    clap/plugin_view.cpp
    clap/plugin_entry.cpp)
if(APPLE)
    target_sources(hep_plugin_impl PRIVATE clap/plugin_view_mac.mm)
    target_link_libraries(hep_plugin_impl PRIVATE "-framework AppKit" "-framework WebKit")
elseif(WIN32)
    target_sources(hep_plugin_impl PRIVATE clap/plugin_view_win.cpp)
endif()
target_include_directories(hep_plugin_impl PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/clap")
target_link_libraries(hep_plugin_impl
    PUBLIC clap
    PRIVATE hep::plugin_editor hep::desktop_support hep::choc hep::compile_options)
set_target_properties(hep_plugin_impl PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(HEP_PLUGIN_FORMATS CLAP VST3)
if(APPLE)
    list(APPEND HEP_PLUGIN_FORMATS AUV2)
endif()

make_clapfirst_plugins(
    TARGET_NAME hephaestus_plugin
    IMPL_TARGET hep_plugin_impl
    OUTPUT_NAME "Hephaestus"
    ENTRY_SOURCE clap/plugin_entry_export.cpp
    BUNDLE_IDENTIFIER "io.github.scafuz.hephaestus.plugin"
    BUNDLE_VERSION ${PROJECT_VERSION}
    COPY_AFTER_BUILD FALSE
    PLUGIN_FORMATS ${HEP_PLUGIN_FORMATS}
    ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin"
    AUV2_MANUFACTURER_NAME "Hephaestus"
    AUV2_MANUFACTURER_CODE "Hphs"
    AUV2_SUBTYPE_CODE "HpFx"
    AUV2_INSTRUMENT_TYPE "aufx")

# The editor's files and the start graph, inside each bundle (Contents/Resources).
set(HEP_PLUGIN_UI_DIRS editor lib locales presets rigs brand)
set(copy_ui "")
foreach(d IN LISTS HEP_PLUGIN_UI_DIRS)
    list(APPEND copy_ui COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PROJECT_SOURCE_DIR}/ui/${d}" "$<TARGET_BUNDLE_CONTENT_DIR:TGT>/Resources/ui/${d}")
endforeach()
foreach(format clap vst3 auv2)
    set(tgt hephaestus_plugin_${format})
    if(NOT TARGET ${tgt})
        continue()
    endif()
    string(REPLACE "TGT" "${tgt}" copy_tgt "${copy_ui}")
    add_custom_command(TARGET ${tgt} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${tgt}>/Resources/graphs"
        ${copy_tgt}
        COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/configs/graphs/guitar-rig.json"
            "$<TARGET_BUNDLE_CONTENT_DIR:${tgt}>/Resources/graphs/guitar-rig.json"
        COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/LICENSE.md" "${PROJECT_SOURCE_DIR}/NOTICE.md"
            "${PROJECT_SOURCE_DIR}/docs/THIRD_PARTY.md" "$<TARGET_BUNDLE_CONTENT_DIR:${tgt}>/Resources"
        VERBATIM)
endforeach()
