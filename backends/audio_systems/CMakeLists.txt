# hep_audio_systems — the platform's audio backends behind hep::audio::AudioSystem.
add_library(hep_audio_systems STATIC src/audio_systems.cpp)
add_library(hep::audio_systems ALIAS hep_audio_systems)
target_include_directories(hep_audio_systems PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hep_audio_systems PUBLIC hep::audio PRIVATE hep::compile_options)
if(APPLE)
    target_link_libraries(hep_audio_systems PRIVATE hep::coreaudio)
endif()
