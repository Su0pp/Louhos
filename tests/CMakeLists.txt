find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
set(SRC ${CMAKE_SOURCE_DIR}/src)
qt_add_executable(tst_louhos tst_louhos.cpp standin.h
    ${SRC}/util.cpp ${SRC}/mcversion.cpp ${SRC}/downloader.h ${SRC}/downloader.cpp ${SRC}/installer.h ${SRC}/installer.cpp
    ${SRC}/versions.h ${SRC}/versions.cpp ${SRC}/keyring.cpp ${SRC}/accounts.h ${SRC}/accounts.cpp
    ${SRC}/instances.h ${SRC}/instances.cpp ${SRC}/gamelog.h ${SRC}/gamelog.cpp ${SRC}/loaders.h ${SRC}/loaders.cpp
    ${SRC}/content.h ${SRC}/content.cpp ${SRC}/modrinth.h ${SRC}/modrinth.cpp ${SRC}/filepicker.h ${SRC}/filepicker.cpp ${SRC}/packs.h ${SRC}/packs.cpp ${SRC}/shots.h ${SRC}/shots.cpp ${SRC}/crash.h ${SRC}/crash.cpp ${SRC}/worlds.h ${SRC}/worlds.cpp ${SRC}/history.h ${SRC}/history.cpp ${SRC}/modcheck.h ${SRC}/modcheck.cpp ${SRC}/shared.h ${SRC}/shared.cpp ${SRC}/modsets.h ${SRC}/modsets.cpp ${SRC}/storage.h ${SRC}/storage.cpp ${SRC}/discord.h ${SRC}/discord.cpp ${SRC}/packexport.h ${SRC}/packexport.cpp ${SRC}/java.cpp ${SRC}/speed.cpp ${SRC}/modhunt.h ${SRC}/modhunt.cpp ${SRC}/packorder.cpp ${SRC}/modclash.cpp ${SRC}/materials.h ${SRC}/materials.cpp ${SRC}/stats.h ${SRC}/stats.cpp ${SRC}/schematics.h ${SRC}/schematics.cpp ${SRC}/modversions.h ${SRC}/modversions.cpp ${SRC}/contentview.h ${SRC}/servers.h ${SRC}/servers.cpp ${SRC}/skins.h ${SRC}/skins.cpp ${SRC}/skinview.h ${SRC}/skinview.cpp ${SRC}/logview.h ${SRC}/core.h ${SRC}/core.cpp)
target_include_directories(tst_louhos PRIVATE ${SRC})
target_compile_definitions(tst_louhos PRIVATE LOUHOS_VERSION="test")
target_link_libraries(tst_louhos PRIVATE Qt6::Core Qt6::DBus Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::Test PkgConfig::LIBARCHIVE)
add_test(NAME louhos COMMAND tst_louhos)
set_tests_properties(louhos PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
