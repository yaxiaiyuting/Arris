add_library(arris_audio STATIC
    IAudioEngine.hpp
    MediaControls.hpp
    MpvAudioEngine.hpp
    MpvAudioEngine.cpp
    PlaybackController.hpp
    PlaybackController.cpp
    AudioCapture.hpp
    AudioCapture.cpp
)

target_include_directories(arris_audio PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(arris_audio PUBLIC
    arris_core
    arris_providers
    arris_warnings
    Qt6::Core
    Arris::mpv
)

if(WIN32)
    target_sources(arris_audio PRIVATE WasapiCapture.hpp WasapiCapture.cpp)
    target_link_libraries(arris_audio PRIVATE
        ole32 uuid ksguid Arris::swresample Arris::avutil)
    if(NOT ARRIS_LEGACY_WIN7)
        target_sources(arris_audio PRIVATE WindowsMediaControls.hpp WindowsMediaControls.cpp)
        target_include_directories(arris_audio SYSTEM PRIVATE ${CPPWINRT_INCLUDE_DIR})
        target_link_libraries(arris_audio PRIVATE runtimeobject)
    endif()
else()
    target_sources(arris_audio PRIVATE Mpris2Service.hpp Mpris2Service.cpp)
    target_link_libraries(arris_audio PUBLIC Qt6::DBus)
endif()
