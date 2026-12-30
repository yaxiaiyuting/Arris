add_library(arris_core STATIC
    Models.hpp
    QualityLadder.hpp
    QualityLadder.cpp
    QueueEngine.hpp
    QueueEngine.cpp
    EqualizerModel.hpp
    EqualizerModel.cpp
    QqDes.hpp
    QqDes.cpp
    LyricsEngine.hpp
    LyricsEngine.cpp
    CredentialStore.hpp
    CredentialStore.cpp
    SettingsStore.hpp
    SettingsStore.cpp
    LocalScanner.hpp
    LocalScanner.cpp
    LocalStore.hpp
    LocalStore.cpp
    StatsTracker.hpp
    StatsTracker.cpp
    CrossSourceMatcher.hpp
    CrossSourceMatcher.cpp
    AudioFingerprint.hpp
    AudioFingerprint.cpp
)

target_compile_definitions(arris_core PUBLIC ARRIS_APP_ID="${ARRIS_APP_ID}")
target_include_directories(arris_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(arris_core PUBLIC
    Qt6::Core
    TagLib::TagLib
    OpenSSL::Crypto
    ZLIB::ZLIB
    arris_warnings
)

if(WIN32)
    target_link_libraries(arris_core PRIVATE crypt32)
endif()
