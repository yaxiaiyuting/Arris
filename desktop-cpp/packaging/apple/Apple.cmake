# Included at the project root. The desktop and mobile targets deliberately
# share core, providers and PlaybackController, but use native AVFoundation.
if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Darwin|iOS)$")
    message(FATAL_ERROR "Arris supports macOS and iOS device targets only")
endif()
enable_language(OBJCXX)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_EXTENSIONS OFF)
set(QT_NO_SET_XCODE_DEVELOPMENT_TEAM_ID ON)
set(QT_NO_SET_DEFAULT_IOS_LAUNCH_SCREEN ON) # Use UILaunchScreen in our Info.plist.
set(apple_files "${CMAKE_CURRENT_LIST_DIR}")
set(ARRIS_APPLE_PREFIX "" CACHE PATH "Platform-specific static dependencies built by prepare-deps.sh")
set(ARRIS_QT_TRANSLATIONS "" CACHE PATH "Optional directory containing qtbase_zh_CN.qm")
if(IOS)
    if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        message(FATAL_ERROR "Use the iphoneos SDK and device libraries for the ARM64 IPA")
    endif()
    set(platform_name iOS)
    set(minimum_os 18.0)
    set(ARRIS_APP_ID arris-ios)
    set(identifier net.de5.arris.mobile)
else()
    set(platform_name macOS)
    set(minimum_os 14.4)
    set(ARRIS_APP_ID arris-desktop)
    set(identifier net.de5.arris.desktop)
endif()
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS minimum_os)
    message(FATAL_ERROR "Use -DCMAKE_OSX_DEPLOYMENT_TARGET=${minimum_os} or later")
endif()

# Never let CMake pick an unrelated host Homebrew library for an iOS target.
function(arris_apple_dependency target base header)
    set(archive "${ARRIS_APPLE_PREFIX}/lib/lib${base}.a")
    if(NOT EXISTS "${archive}" OR NOT EXISTS "${ARRIS_APPLE_PREFIX}/include/${header}")
        message(FATAL_ERROR "Missing ${target} in ARRIS_APPLE_PREFIX. Run packaging/apple/prepare-deps.sh first.")
    endif()
    add_library(${target} STATIC IMPORTED)
    set_target_properties(${target} PROPERTIES
        IMPORTED_LOCATION "${archive}"
        INTERFACE_INCLUDE_DIRECTORIES "${ARRIS_APPLE_PREFIX}/include")
endfunction()

arris_apple_dependency(TagLib::TagLib tag taglib/fileref.h)
set_property(TARGET TagLib::TagLib APPEND PROPERTY INTERFACE_COMPILE_DEFINITIONS TAGLIB_STATIC)
set_property(TARGET TagLib::TagLib APPEND PROPERTY INTERFACE_INCLUDE_DIRECTORIES
    "${ARRIS_APPLE_PREFIX}/include/taglib")
arris_apple_dependency(OpenSSL::Crypto crypto openssl/evp.h)
if(NOT IOS)
    arris_apple_dependency(Arris::qrencode qrencode qrencode.h)
endif()
find_package(ZLIB REQUIRED)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets Svg Network WebSockets Concurrent)
add_library(arris_warnings INTERFACE)
target_compile_options(arris_warnings INTERFACE -Wall -Wextra -Wno-unused-parameter)
add_subdirectory(src/core)
add_subdirectory(src/providers)
add_library(arris_audio STATIC
    src/audio/IAudioEngine.hpp src/audio/MediaControls.hpp
    src/audio/PlaybackController.cpp src/audio/PlaybackController.hpp
    src/apple/AppleAudioEngine.mm src/apple/AppleAudioEngine.hpp
    src/apple/AppleMediaControls.mm src/apple/AppleMediaControls.hpp
    src/apple/AppleMediaSource.cpp src/apple/AppleMediaSource.hpp)
target_compile_options(arris_audio PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
target_link_libraries(arris_audio PUBLIC arris_core arris_providers arris_warnings
    Qt6::Core Qt6::Network "-framework Foundation" "-framework AVFoundation"
    "-framework MediaPlayer" "-framework CoreMedia")

set(app_sources resources/resources.qrc)
if(IOS)
    target_link_libraries(arris_audio PUBLIC "-framework AVFAudio")
    list(APPEND app_sources
        src/apple/IOSMain.cpp src/apple/MobileFiles.cpp src/apple/MobileFiles.hpp
        src/apple/MobilePaths.hpp src/apple/MobileWindow.cpp src/apple/MobileWindow.hpp
        src/ui/ThemeManager.cpp src/ui/ThemeManager.hpp
        src/ui/widgets/ArrisIcons.cpp src/ui/widgets/ArrisIcons.hpp)
    file(GLOB resources CONFIGURE_DEPENDS "${apple_files}/icons/*.png")
    list(APPEND resources "${apple_files}/PrivacyInfo.xcprivacy")
else()
    target_sources(arris_audio PRIVATE src/audio/AudioCapture.cpp src/audio/AudioCapture.hpp)
    add_subdirectory(src/ui)
    list(APPEND app_sources src/main.cpp src/apple/MacApplication.hpp)
    set(resources "${apple_files}/icons/Arris.icns")
endif()
if(EXISTS "${ARRIS_QT_TRANSLATIONS}/qtbase_zh_CN.qm")
    list(APPEND resources "${ARRIS_QT_TRANSLATIONS}/qtbase_zh_CN.qm")
endif()
set_source_files_properties(${resources} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set(notices LICENSE THIRD_PARTY_NOTICES.md)
set_source_files_properties(${notices} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/Licenses)
qt_add_executable(Arris MANUAL_FINALIZATION MACOSX_BUNDLE
    ${app_sources} ${resources} ${notices})
target_compile_definitions(Arris PRIVATE ARRIS_VERSION="${PROJECT_VERSION}")
target_link_libraries(Arris PRIVATE arris_audio arris_providers arris_core
    Qt6::Widgets Qt6::Svg Qt6::Network Qt6::WebSockets Qt6::Concurrent)
if(IOS)
    qt_import_plugins(Arris NO_DEFAULT INCLUDE
        Qt6::QIOSIntegrationPlugin Qt6::QSecureTransportBackendPlugin
        Qt6::QAppleNetworkInformationPlugin Qt6::QJpegPlugin
        Qt6::QSvgPlugin Qt6::QSvgIconPlugin)
    set_target_properties(Arris PROPERTIES XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
else()
    target_link_libraries(Arris PRIVATE arris_ui)
    set_target_properties(Arris PROPERTIES MACOSX_BUNDLE_ICON_FILE "Arris.icns")
endif()

configure_file("${apple_files}/${platform_name}.plist.in"
               "${CMAKE_CURRENT_BINARY_DIR}/Arris-Info.plist" @ONLY)
set_target_properties(Arris PROPERTIES
    MACOSX_BUNDLE TRUE MACOSX_BUNDLE_BUNDLE_NAME Arris
    MACOSX_BUNDLE_GUI_IDENTIFIER "${identifier}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Arris-Info.plist"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${identifier}"
    XCODE_ATTRIBUTE_GENERATE_INFOPLIST_FILE NO)
qt_finalize_executable(Arris)
install(TARGETS Arris BUNDLE DESTINATION .)
