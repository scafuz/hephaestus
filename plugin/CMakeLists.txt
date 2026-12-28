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

set(HEP_PLUGIN_FORMATS CLAP VST3)
if(APPLE)
    list(APPEND HEP_PLUGIN_FORMATS AUV2)
endif()

# The editor's files and the start graphs, inside each bundle (Contents/Resources).
# Both plugins carry both pages: the LIVE page borrows the editor's style and widgets.
set(HEP_PLUGIN_UI_DIRS editor live lib locales presets rigs brand)

# One plugin, as CLAP, VST3 and AUv2 bundles:
# hep_add_plugin(<prefix> <name> <bundle id> <AU subtype> <RIG|LIVE>)
# The code is one static library per plugin (the edition is a compile-time choice,
# plugin_edition.hpp); make_clapfirst_plugins assembles the bundles around it.
function(hep_add_plugin prefix name bundle_id au_subtype edition)
    set(impl ${prefix}_impl)
    add_library(${impl} STATIC
        clap/hep_plugin.cpp
        clap/plugin_gui.cpp
        clap/plugin_params.cpp
        clap/plugin_view.cpp
        clap/plugin_entry.cpp)
    if(APPLE)
        target_sources(${impl} PRIVATE clap/plugin_view_mac.mm)
        target_link_libraries(${impl} PRIVATE "-framework AppKit" "-framework WebKit")
    elseif(WIN32)
        target_sources(${impl} PRIVATE clap/plugin_view_win.cpp)
    endif()
    if(edition STREQUAL "LIVE")
        target_compile_definitions(${impl} PRIVATE HEP_PLUGIN_LIVE=1)
    endif()
    target_include_directories(${impl} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/clap")
    target_link_libraries(${impl}
        PUBLIC clap
        PRIVATE hep::plugin_editor hep::desktop_support hep::choc hep::compile_options)
    set_target_properties(${impl} PROPERTIES POSITION_INDEPENDENT_CODE ON)

    make_clapfirst_plugins(
        TARGET_NAME ${prefix}
        IMPL_TARGET ${impl}
        OUTPUT_NAME "${name}"
        ENTRY_SOURCE clap/plugin_entry_export.cpp
        BUNDLE_IDENTIFIER "${bundle_id}"
        BUNDLE_VERSION ${PROJECT_VERSION}
        COPY_AFTER_BUILD FALSE
        PLUGIN_FORMATS ${HEP_PLUGIN_FORMATS}
        ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin"
        AUV2_MANUFACTURER_NAME "Hephaestus"
        AUV2_MANUFACTURER_CODE "Hphs"
        AUV2_SUBTYPE_CODE "${au_subtype}"
        AUV2_INSTRUMENT_TYPE "aufx")

    foreach(format clap vst3 auv2)
        set(tgt ${prefix}_${format})
        if(NOT TARGET ${tgt})
            continue()
        endif()
        # macOS: <bundle>/Contents/Resources. Windows: a Resources folder next to the binary
        # (.vst3: Contents/x86_64-win/Resources; .clap: next to the file); plugin_entry.cpp looks there.
        if(APPLE)
            set(res "$<TARGET_BUNDLE_CONTENT_DIR:${tgt}>/Resources")
        else()
            set(res "$<TARGET_FILE_DIR:${tgt}>/Resources")
        endif()
        set(copy_ui "")
        foreach(d IN LISTS HEP_PLUGIN_UI_DIRS)
            list(APPEND copy_ui COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/${d}" "${res}/ui/${d}")
        endforeach()
        # A target of its own, run on every build: a change to the pages alone relinks nothing,
        # so a POST_BUILD step would leave the bundle's pages stale.
        add_custom_target(${tgt}_resources ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory "${res}/graphs"
            ${copy_ui}
            COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/configs/graphs/guitar-rig.json"
                "${PROJECT_SOURCE_DIR}/configs/graphs/live-start.json" "${res}/graphs"
            COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/LICENSE.md" "${PROJECT_SOURCE_DIR}/NOTICE.md"
                "${PROJECT_SOURCE_DIR}/docs/THIRD_PARTY.md" "${res}"
            VERBATIM)
        add_dependencies(${tgt}_resources ${tgt})
    endforeach()
endfunction()

hep_add_plugin(hephaestus_plugin "Hephaestus" "io.github.scafuz.hephaestus.plugin" "HpFx" RIG)
hep_add_plugin(hephaestus_live_plugin "Hephaestus LIVE" "io.github.scafuz.hephaestus.live.plugin" "HpLv" LIVE)

# Development only (macOS): the rig plugin's window and in-process link, without a DAW.
if(APPLE)
    add_executable(plugin-window-dev clap/plugin_window_dev.mm)
    target_link_libraries(plugin-window-dev PRIVATE hephaestus_plugin_impl hep::plugin_core hep::choc hep::compile_options
        "-framework AppKit" "-framework WebKit")
endif()
