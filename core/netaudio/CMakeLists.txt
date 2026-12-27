# hep_netaudio — audio blocks between the plugin and a unit over UDP (ADR-0006 §5),
# shared by both sides and tested over loopback.
add_library(hep_netaudio STATIC
    src/wire.cpp
    src/assembler.cpp
    src/insert_client.cpp
    src/insert_server.cpp
    src/udp_socket.cpp
)
add_library(hep::netaudio ALIAS hep_netaudio)
target_include_directories(hep_netaudio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
find_package(Threads REQUIRED)
target_link_libraries(hep_netaudio PUBLIC Threads::Threads PRIVATE hep::compile_options)
if(WIN32)
    target_link_libraries(hep_netaudio PRIVATE ws2_32)
endif()
