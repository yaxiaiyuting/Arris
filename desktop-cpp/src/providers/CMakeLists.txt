add_library(arris_providers STATIC
    ProviderTypes.hpp
    CryptoUtils.hpp
    CryptoUtils.cpp
    NeteaseClient.hpp
    NeteaseClient.cpp
    QqClient.hpp
    QqClient.cpp
    BiliClient.hpp
    BiliClient.cpp
    ArtworkCache.hpp
    ArtworkCache.cpp
    OfflineAudioCache.hpp
    OfflineAudioCache.cpp
    TogetherClient.hpp
    TogetherClient.cpp
    ProviderManager.hpp
    ProviderManager.cpp
)

if(NOT IOS)
    target_sources(arris_providers PRIVATE
        DesktopUpdater.hpp
        DesktopUpdater.cpp
    )
endif()

target_include_directories(arris_providers PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(arris_providers PUBLIC
    arris_core
    arris_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::WebSockets
    OpenSSL::Crypto
    ZLIB::ZLIB
)
