# The desktop app (ADR-0004): engine + protocol server in process, the editor
# in a native WebView (choc). macOS: Hephaestus.app; Windows: Hephaestus.exe.

add_library(hep_desktop_support STATIC desktop_resources.cpp)
add_library(hep::desktop_support ALIAS hep_desktop_support)
target_include_directories(hep_desktop_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hep_desktop_support PRIVATE hep::compile_options)

if(NOT (APPLE OR WIN32))
    return()
endif()

set(HEP_APP_RESOURCES
    "${PROJECT_SOURCE_DIR}/ui/editor" "${PROJECT_SOURCE_DIR}/ui/lib" "${PROJECT_SOURCE_DIR}/ui/locales"
    "${PROJECT_SOURCE_DIR}/ui/presets" "${PROJECT_SOURCE_DIR}/ui/rigs" "${PROJECT_SOURCE_DIR}/ui/brand"
    "${PROJECT_SOURCE_DIR}/ui/live")

if(APPLE)
    enable_language(OBJCXX)
    add_executable(hephaestus-app MACOSX_BUNDLE main.cpp macos/app_menu.mm)
    set_source_files_properties(macos/app_menu.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_target_properties(hephaestus-app PROPERTIES
        OUTPUT_NAME "Hephaestus"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.scafuz.hephaestus"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
    target_link_libraries(hephaestus-app PRIVATE "-framework WebKit" "-framework Cocoa")
    set(HEP_APP_RES_DIR "$<TARGET_BUNDLE_CONTENT_DIR:hephaestus-app>/Resources")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/macos/Hephaestus.icns")
        add_custom_command(TARGET hephaestus-app POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/macos/Hephaestus.icns" "${HEP_APP_RES_DIR}/Hephaestus.icns")
    endif()
else()
    set(HEP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/windows/Hephaestus.ico")
    configure_file(windows/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
    add_executable(hephaestus-app WIN32 main.cpp app_menu_none.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/app.rc" windows/hephaestus.manifest)
    set_target_properties(hephaestus-app PROPERTIES OUTPUT_NAME "Hephaestus")
    # A GUI program (no console window) that still starts at main().
    target_link_options(hephaestus-app PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/ENTRY:mainCRTStartup>)
    set(HEP_APP_RES_DIR "$<TARGET_FILE_DIR:hephaestus-app>")
endif()

target_link_libraries(hephaestus-app PRIVATE hep::cli hep::desktop_support hep::choc hep::compile_options)

# The editor files and the start graph, next to the program.
add_custom_command(TARGET hephaestus-app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${HEP_APP_RES_DIR}/ui" "${HEP_APP_RES_DIR}/graphs"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/editor" "${HEP_APP_RES_DIR}/ui/editor"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/lib" "${HEP_APP_RES_DIR}/ui/lib"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/locales" "${HEP_APP_RES_DIR}/ui/locales"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/presets" "${HEP_APP_RES_DIR}/ui/presets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/rigs" "${HEP_APP_RES_DIR}/ui/rigs"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/brand" "${HEP_APP_RES_DIR}/ui/brand"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/ui/live" "${HEP_APP_RES_DIR}/ui/live"
    COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/configs/graphs/guitar-rig.json" "${HEP_APP_RES_DIR}/graphs/guitar-rig.json"
    COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/LICENSE.md" "${PROJECT_SOURCE_DIR}/NOTICE.md"
            "${PROJECT_SOURCE_DIR}/docs/THIRD_PARTY.md" "${HEP_APP_RES_DIR}"
    VERBATIM)
