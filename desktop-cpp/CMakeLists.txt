cmake_minimum_required(VERSION 3.22)
project(arris-desktop VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

include(CTest)
include(GNUInstallDirs)

find_package(Qt6 REQUIRED COMPONENTS
    Core Gui Widgets Svg Network WebSockets Concurrent
)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(ZLIB REQUIRED)

if(WIN32)
    enable_language(RC)
    find_package(TagLib CONFIG REQUIRED)
    # Link the shared import libraries. mpv.pc also pulls in the private
    # dependency graph for a static player, including video renderers.
    function(arris_import_library name header)
        find_path(${name}_INCLUDE_DIR NAMES "${header}" REQUIRED)
        find_library(${name}_LIBRARY NAMES "${name}" REQUIRED)
        add_library(Arris::${name} UNKNOWN IMPORTED)
        set_target_properties(Arris::${name} PROPERTIES
            IMPORTED_LOCATION "${${name}_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${${name}_INCLUDE_DIR}"
        )
    endfunction()
    arris_import_library(mpv mpv/client.h)
    arris_import_library(qrencode qrencode.h)
    arris_import_library(swresample libswresample/swresample.h)
    arris_import_library(avutil libavutil/channel_layout.h)
    find_path(CPPWINRT_INCLUDE_DIR winrt/Windows.Media.h REQUIRED)
else()
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
    pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)
    pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
    add_library(Arris::mpv ALIAS PkgConfig::MPV)
    add_library(TagLib::TagLib ALIAS PkgConfig::TAGLIB)
    add_library(Arris::qrencode ALIAS PkgConfig::QRENCODE)
endif()

add_library(arris_warnings INTERFACE)
if(MSVC)
    target_compile_options(arris_warnings INTERFACE /W4 /utf-8 /permissive-)
else()
    target_compile_options(arris_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()
if(WIN32)
    target_compile_definitions(arris_warnings INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_subdirectory(src/core)
add_subdirectory(src/providers)
add_subdirectory(src/audio)
add_subdirectory(src/ui)

add_executable(arris-desktop
    src/main.cpp
    resources/resources.qrc
)
target_compile_definitions(arris-desktop PRIVATE ARRIS_VERSION="${PROJECT_VERSION}")
target_link_libraries(arris-desktop PRIVATE
    arris_ui
    arris_audio
    arris_providers
    arris_core
    arris_warnings
    Qt6::Widgets
    Qt6::Svg
    Qt6::Network
    Qt6::WebSockets
)

if(WIN32)
    set_target_properties(arris-desktop PROPERTIES WIN32_EXECUTABLE TRUE)
    configure_file(resources/windows/arris.rc arris.rc @ONLY)
    configure_file(packaging/windows/installer.nsi installer.nsi @ONLY)
    target_sources(arris-desktop PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/arris.rc")
    target_include_directories(arris-desktop PRIVATE resources/windows)
    install(TARGETS arris-desktop RUNTIME DESTINATION .)
    install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION licenses/arris-desktop)
else()
    install(TARGETS arris-desktop RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES resources/arris-desktop.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/icons/tux-launcher.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME arris-desktop.svg)
    install(FILES LICENSE THIRD_PARTY_NOTICES.md
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/arris-desktop)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
