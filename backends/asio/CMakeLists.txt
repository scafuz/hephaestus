# ASIO backend (Windows). The driver-free logic builds everywhere and is tested
# on every platform; the backend itself needs the Steinberg ASIO SDK, fetched at
# configure time (cmake/Dependencies.cmake), never committed.

add_library(hep_asio_logic STATIC src/asio_logic.cpp)
add_library(hep::asio_logic ALIAS hep_asio_logic)
target_include_directories(hep_asio_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(hep_asio_logic PUBLIC hep::audio PRIVATE hep::compile_options)

if(WIN32 AND HEP_ASIO)
    # The SDK's own sources, with their own flags (third-party: no project warnings).
    add_library(hep_asio_sdk STATIC
        "${asiosdk_SOURCE_DIR}/common/asio.cpp"
        "${asiosdk_SOURCE_DIR}/host/asiodrivers.cpp"
        "${asiosdk_SOURCE_DIR}/host/pc/asiolist.cpp")
    target_include_directories(hep_asio_sdk SYSTEM PUBLIC
        "${asiosdk_SOURCE_DIR}" "${asiosdk_SOURCE_DIR}/common" "${asiosdk_SOURCE_DIR}/host" "${asiosdk_SOURCE_DIR}/host/pc")
    target_compile_definitions(hep_asio_sdk PUBLIC WIN32 _CRT_SECURE_NO_DEPRECATE NOMINMAX)
    target_compile_options(hep_asio_sdk PRIVATE /W0)
    target_link_libraries(hep_asio_sdk PUBLIC ole32 advapi32 user32)

    add_library(hep_asio STATIC
        src/asio_driver.cpp
        src/asio_stream.cpp
        src/asio_system.cpp
        src/host_thread.cpp)
    add_library(hep::asio ALIAS hep_asio)
    target_include_directories(hep_asio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(hep_asio PUBLIC hep::audio PRIVATE hep::asio_logic hep_asio_sdk hep::compile_options)
endif()
