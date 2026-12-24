# hep_wasapi — Windows WASAPI backend: endpoints in exclusive, event-driven mode.
add_library(hep_wasapi STATIC
    src/com_util.cpp
    src/devices.cpp
    src/stream.cpp
    src/system.cpp
)
add_library(hep::wasapi ALIAS hep_wasapi)
target_include_directories(hep_wasapi PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_wasapi PUBLIC hep::audio PRIVATE ole32 avrt hep::compile_options)
