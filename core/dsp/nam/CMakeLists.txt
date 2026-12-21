# NAM kernel: NeuralAmpModelerCore built as a third-party static library, plus
# hep_dsp_nam, our real-time wrapper around it. Kept apart from hep_dsp because
# hep_dsp is header-only and depends on the STL alone; this one needs Eigen,
# nlohmann/json and compiled third-party code.

# --- Shared usage requirements of NAM core (headers, defines) ----------------
# NAM_SAMPLE_FLOAT: the engine runs in float, so NAM processes float buffers
# directly (no double conversion). EIGEN_MPL2_ONLY: refuse any non-MPL2 Eigen
# code. EIGEN_RUNTIME_NO_MALLOC: lets tests forbid Eigen heap allocation around
# process() (checked by eigen_assert, i.e. in builds without NDEBUG).
add_library(hep_nam_core_headers INTERFACE)
target_include_directories(hep_nam_core_headers SYSTEM INTERFACE
    "${nam_core_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/shim"
    "${eigen_SOURCE_DIR}")
target_compile_definitions(hep_nam_core_headers INTERFACE
    NAM_SAMPLE_FLOAT
    NAM_ENABLE_A2_FAST
    EIGEN_MPL2_ONLY
    EIGEN_RUNTIME_NO_MALLOC)
target_link_libraries(hep_nam_core_headers INTERFACE nlohmann_json::nlohmann_json)
target_compile_features(hep_nam_core_headers INTERFACE cxx_std_20)

# --- NAM core sources ---------------------------------------------------------
# Third-party code: compiled without our warning set (-w) so warnings-as-errors
# builds stay green, but with the same sanitizer flags as the rest of the build.
file(GLOB HEP_NAM_CORE_SOURCES CONFIGURE_DEPENDS
    "${nam_core_SOURCE_DIR}/NAM/*.cpp"
    "${nam_core_SOURCE_DIR}/NAM/wavenet/*.cpp")
add_library(hep_nam_core STATIC ${HEP_NAM_CORE_SOURCES})
target_link_libraries(hep_nam_core PUBLIC hep_nam_core_headers)
target_compile_options(hep_nam_core PRIVATE
    $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-w -fno-fast-math>)
if(HEP_SANITIZE)
    target_compile_options(hep_nam_core PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()
if(HEP_NATIVE_TUNING AND APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    target_compile_options(hep_nam_core PRIVATE -mcpu=apple-m1)
endif()

# --- hep_dsp_nam: NamProcessor ------------------------------------------------
# NAM types stay behind a pimpl: consumers see only STL types.
add_library(hep_dsp_nam STATIC
    src/nam_model_check.cpp
    src/nam_processor.cpp)
add_library(hep::dsp_nam ALIAS hep_dsp_nam)
target_include_directories(hep_dsp_nam PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_dsp_nam
    PUBLIC hep::dsp nlohmann_json::nlohmann_json
    PRIVATE hep_nam_core hep::compile_options)
target_compile_features(hep_dsp_nam PUBLIC cxx_std_20)
