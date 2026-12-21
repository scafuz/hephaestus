# hep_dsp — header-only DSP kernels. Depends on the STL only: no I/O, no engine types.
add_library(hep_dsp INTERFACE)
add_library(hep::dsp ALIAS hep_dsp)
target_include_directories(hep_dsp INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(hep_dsp INTERFACE cxx_std_20)
