cmake_minimum_required(VERSION 3.21)
project(louhos VERSION 1.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core DBus Gui Network Qml Quick QuickControls2)
qt_standard_project_setup()
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)
option(LOUHOS_WITH_KEYRING "Keep the sign-in in the desktop's keyring (needs libsecret)" ON)
if(LOUHOS_WITH_KEYRING)
    pkg_check_modules(SECRET REQUIRED IMPORTED_TARGET libsecret-1)
endif()

set(QML_NAMES Main Theme Icons Format Label Tile Field Segmented Dialog_ LookPicker PlayButton ProgressLine
    Snackbar IconButton M3Button ScrollBarM3 TipM3 WheelScroller SettingRow SettingField Switch_ ProjectIcon LoaderPicker ContentTab BrowsePage PackDialog ImportPage FabMenu MemoryField WorldsTab ShotsTab ShotViewer CrashCard AddButton RoundedImage AccountMenu Head PopMenu AskName CopyDialog ShareChooser SetsButton StoragePage InstanceCard WindowChooser HistoryDialog LogPanel ServersTab SkinsPage Changelog VersionRows VersionsDialog UpdatesDialog ShareLogDialog ExportDialog VersionPicker NewInstanceDialog
    LibraryPage HuntDialog HuntPanel CardChooser StatsPage SchematicsTab PickDialog MaterialsDialog ClashDialog FilterPanel InstancePage AccountsPage SettingsPage)
foreach(n IN LISTS QML_NAMES)
    list(APPEND QML_PATHS qml/${n}.qml)
    set_source_files_properties(qml/${n}.qml PROPERTIES QT_RESOURCE_ALIAS ${n}.qml)
endforeach()
set_source_files_properties(qml/Theme.qml qml/Icons.qml qml/Format.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_executable(louhos src/main.cpp src/pictures.h)
qt_add_qml_module(louhos
    URI Louhos
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    RESOURCES data/icons/louhos.png
    SOURCES
        src/util.h src/util.cpp
        src/mcversion.h src/mcversion.cpp
        src/downloader.h src/downloader.cpp
        src/installer.h src/installer.cpp
        src/versions.h src/versions.cpp
        src/keyring.h src/keyring.cpp
        src/accounts.h src/accounts.cpp
        src/instances.h src/instances.cpp
        src/gamelog.h src/gamelog.cpp
        src/loaders.h src/loaders.cpp
        src/content.h src/content.cpp
        src/modrinth.h src/modrinth.cpp
        src/filepicker.h src/filepicker.cpp
        src/packs.h src/packs.cpp
        src/shots.h src/shots.cpp
        src/crash.h src/crash.cpp
        src/worlds.h src/worlds.cpp
        src/colorscheme.h src/colorscheme.cpp src/shellstate.h src/scaledload.h
        src/history.h src/history.cpp src/modcheck.h src/modcheck.cpp
        src/shared.h src/shared.cpp src/modsets.h src/modsets.cpp src/storage.h src/storage.cpp
        src/discord.h src/discord.cpp src/packexport.h src/packexport.cpp src/servers.h src/servers.cpp src/skins.h src/skins.cpp src/skinview.h src/skinview.cpp
        src/modversions.h src/modversions.cpp src/contentview.h
        src/logview.h src/java.h src/java.cpp src/speed.h src/speed.cpp src/modhunt.h src/modhunt.cpp src/options.h src/packorder.h src/packorder.cpp src/modclash.h src/modclash.cpp src/materials.h src/materials.cpp src/stats.h src/stats.cpp src/schematics.h src/schematics.cpp
        src/core.h src/core.cpp
    QML_FILES ${QML_PATHS}
)
target_include_directories(louhos PRIVATE src)
target_link_libraries(louhos PRIVATE Qt6::Core Qt6::DBus Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 PkgConfig::LIBARCHIVE)
target_compile_definitions(louhos PRIVATE LOUHOS_VERSION="${PROJECT_VERSION}")
if(LOUHOS_WITH_KEYRING)
    target_link_libraries(louhos PRIVATE PkgConfig::SECRET)
    target_compile_definitions(louhos PRIVATE LOUHOS_HAVE_SECRET)
endif()

# cmake -DLOUHOS_TESTS=ON, then: ctest --test-dir build --output-on-failure
option(LOUHOS_TESTS "Build the automatic tests" OFF)
if(LOUHOS_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS louhos RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/louhos.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/louhos.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES data/icons/louhos.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
