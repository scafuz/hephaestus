# hep_dsp — DSP kernels. Depends on the STL and PFFFT only: no I/O, no engine types.
# Most kernels are header-only; the FFT-based ones (convolver, IR preparation)
# are compiled here so PFFFT stays a private detail.
add_library(hep_dsp STATIC
    src/fft.cpp
    src/convolver_stage.cpp
    src/partitioned_convolver.cpp
    src/impulse.cpp)
add_library(hep::dsp ALIAS hep_dsp)
target_include_directories(hep_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(hep_dsp PUBLIC cxx_std_20)
target_link_libraries(hep_dsp PRIVATE hep::pffft hep::compile_options)
