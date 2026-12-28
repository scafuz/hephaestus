# The desktop app (ADR-0004): engine + protocol server in process, the editor
# in a native WebView (choc). Two apps (ADR-0005): Hephaestus (the rig editor) and
# Hephaestus LIVE (the mixing console). macOS: <name>.app; Windows: <name>.exe.

add_library(hep_desktop_support STATIC desktop_resources.cpp)
add_library(hep::desktop_support ALIAS hep_desktop_support)
target_include_directories(hep_desktop_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hep_desktop_support PRIVATE hep::compile_options)

if(NOT (APPLE OR WIN32))
    return()
endif()

# The editor and the rig library folders the RIG app ships; the files the LIVE page
# borrows from the editor (style, icons, widgets, the MIDI and audio panels, the block editor, block presets).
set(HEP_RIG_UI_DIRS editor lib locales presets rigs brand)
set(HEP_LIVE_UI_DIRS live lib locales presets brand)
set(HEP_LIVE_EDITOR_FILES editor.css block-editor.css asset-manager.css js/icons.js js/widgets.js js/midi-model.js js/midi-panel.js
    js/audio-model.js js/audio-panel.js js/asset-model.js js/asset-picker.js js/tone3000.js js/tone3000-panel.js js/asset-manager.js js/geq-model.js js/sidechain-model.js js/viz-model.js js/viz.js js/block-editor.js js/library-model.js
    js/preset-model.js js/preset-bar.js)

# One desktop app: hep_add_desktop_app(<target> <name> <bundle id> <icon base> <RIG|LIVE> <start graph>)
# macOS: <name>.app; Windows: <name>.exe. Both run the same engine and server (ADR-0004);
# each opens its own page and keeps its own library and MIDI settings (ADR-0005).
function(hep_add_desktop_app target name bundle_id icon edition graph)
    if(edition STREQUAL "LIVE")
        set(dirs ${HEP_LIVE_UI_DIRS})
    else()
        set(dirs ${HEP_RIG_UI_DIRS})
    endif()
    set(resources "")
    foreach(d IN LISTS dirs)
        list(APPEND resources "${PROJECT_SOURCE_DIR}/ui/${d}")
    endforeach()

    if(APPLE)
        add_executable(${target} MACOSX_BUNDLE main.cpp macos/app_menu.mm)
        set_source_files_properties(macos/app_menu.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME "${name}"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in"
            MACOSX_BUNDLE_BUNDLE_NAME "${name}"
            MACOSX_BUNDLE_ICON_FILE "${icon}"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${bundle_id}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
        target_link_libraries(${target} PRIVATE "-framework WebKit" "-framework Cocoa")
        set(res_dir "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/macos/${icon}.icns" "${res_dir}/${icon}.icns")
    else()
        set(HEP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/windows/${icon}.ico")
        set(HEP_APP_NAME "${name}")
        configure_file(windows/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" @ONLY)
        add_executable(${target} WIN32 main.cpp app_menu_none.cpp
            "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" windows/hephaestus.manifest)
        set_target_properties(${target} PROPERTIES OUTPUT_NAME "${name}")
        # A GUI program (no console window) that still starts at main().
        target_link_options(${target} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/ENTRY:mainCRTStartup>)
        # Next to the .exe: each Windows app builds into a folder of its own.
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}")
        set(res_dir "$<TARGET_FILE_DIR:${target}>")
    endif()
    if(edition STREQUAL "LIVE")
        target_compile_definitions(${target} PRIVATE HEP_EDITION_LIVE=1)
    endif()
    target_link_libraries(${target} PRIVATE hep::cli hep::desktop_support hep::choc hep::compile_options)

    # The page files and the start graph, next to the program.
    set(copy_ui "")
    foreach(d IN LISTS dirs)
        list(APPEND copy_ui COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/${d}" "${res_dir}/ui/${d}")
    endforeach()
    if(edition STREQUAL "LIVE")
        foreach(f IN LISTS HEP_LIVE_EDITOR_FILES)
            get_filename_component(sub "${f}" DIRECTORY)
            list(APPEND copy_ui COMMAND ${CMAKE_COMMAND} -E make_directory "${res_dir}/ui/editor/${sub}"
                COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/ui/editor/${f}" "${res_dir}/ui/editor/${f}")
        endforeach()
    endif()
    # A target of its own that runs on every build: a change to the page alone reaches the app
    # (a POST_BUILD step would wait for the program to be relinked).
    add_custom_target(${target}-ui ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${res_dir}/ui" "${res_dir}/graphs"
        ${copy_ui}
        COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/configs/graphs/${graph}" "${res_dir}/graphs/${graph}"
        COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/LICENSE.md" "${PROJECT_SOURCE_DIR}/NOTICE.md"
                "${PROJECT_SOURCE_DIR}/docs/THIRD_PARTY.md" "${res_dir}"
        VERBATIM)
    add_dependencies(${target}-ui ${target})
endfunction()

if(APPLE)
    enable_language(OBJCXX)
endif()
hep_add_desktop_app(hephaestus-app "Hephaestus" "io.github.scafuz.hephaestus" "Hephaestus" RIG "guitar-rig.json")
hep_add_desktop_app(hephaestus-live-app "Hephaestus LIVE" "io.github.scafuz.hephaestus.live" "HephaestusLive" LIVE "live-start.json")
