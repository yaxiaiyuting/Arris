add_library(arris_ui STATIC
    ThemeManager.hpp
    ThemeManager.cpp
    widgets/ArrisIcons.hpp
    widgets/ArrisIcons.cpp
    widgets/ArrisWidgets.hpp
    widgets/ArrisWidgets.cpp
    widgets/MetroSidebar.hpp
    widgets/MetroSidebar.cpp
    widgets/SongListView.hpp
    widgets/SongListView.cpp
    pages/HomePage.hpp
    pages/HomePage.cpp
    pages/SearchPage.hpp
    pages/SearchPage.cpp
    pages/DetailPages.hpp
    pages/DetailPages.cpp
    pages/LibraryPage.hpp
    pages/LibraryPage.cpp
    pages/LocalPlaylistDetailPage.hpp
    pages/LocalPlaylistDetailPage.cpp
    pages/StatsPage.hpp
    pages/StatsPage.cpp
    pages/TogetherPage.hpp
    pages/TogetherPage.cpp
    pages/SettingsPage.hpp
    pages/SettingsPage.cpp
    player/LyricsCanvasWidget.hpp
    player/LyricsCanvasWidget.cpp
    player/QueuePanel.hpp
    player/QueuePanel.cpp
    player/EqualizerDialog.hpp
    player/EqualizerDialog.cpp
    player/MiniPlayerTray.hpp
    player/MiniPlayerTray.cpp
    player/NowPlayingView.hpp
    player/NowPlayingView.cpp
    player/DesktopLyricsWindow.hpp
    player/DesktopLyricsWindow.cpp
    player/RecognizeDialog.hpp
    player/RecognizeDialog.cpp
    MainWindow.hpp
    MainWindow.cpp
    UpdateDialog.hpp
    UpdateDialog.cpp
    SingleInstanceGuard.hpp
    SingleInstanceGuard.cpp
)

target_include_directories(arris_ui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(arris_ui PUBLIC
    arris_core
    arris_providers
    arris_audio
    arris_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::Network
    Qt6::Concurrent
    Arris::qrencode
)

if(TARGET LayerShellQt::Interface)
    target_link_libraries(arris_ui PUBLIC LayerShellQt::Interface)
    target_compile_definitions(arris_ui PUBLIC ARRIS_HAS_LAYER_SHELL_QT=1)
endif()
