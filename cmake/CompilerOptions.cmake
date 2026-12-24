# Shared warning/optimisation flags. No -ffast-math anywhere (spec §3.1).

add_library(hep_compile_options INTERFACE)
add_library(hep::compile_options ALIAS hep_compile_options)

target_compile_options(hep_compile_options INTERFACE
    $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:
        -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor
        -Wold-style-cast -Wcast-align -Wnull-dereference -Wdouble-promotion
        -fno-fast-math>
    $<$<AND:$<CXX_COMPILER_ID:Clang,AppleClang,GNU>,$<BOOL:${HEP_WERROR}>>:-Werror>
    # MSVC: standard conformance, UTF-8 sources, strict IEEE floating point.
    # C4324: padding added by alignas, which is what alignas is for (cache lines).
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor /fp:precise /EHsc /wd4324>
    $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<BOOL:${HEP_WERROR}>>:/WX>
)
if(MSVC)
    # min/max macros and the rest of <windows.h> stay out of our code.
    # _CRT_SECURE_NO_WARNINGS: the standard C functions (fopen...) are used as the standard defines them.
    target_compile_definitions(hep_compile_options INTERFACE
        NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
endif()

# Apple ld warns when a static library reaches the link line twice through
# separate targets (hep_control and hep_offline both depend on hep_engine).
if(APPLE)
    target_link_options(hep_compile_options INTERFACE LINKER:-no_warn_duplicate_libraries)
endif()

if(HEP_SANITIZE)
    target_compile_options(hep_compile_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(hep_compile_options INTERFACE
        -fsanitize=address,undefined)
endif()

if(HEP_NATIVE_TUNING)
    if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        target_compile_options(hep_compile_options INTERFACE -mcpu=apple-m1)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64")
        target_compile_options(hep_compile_options INTERFACE -mcpu=cortex-a76)
    endif()
endif()
