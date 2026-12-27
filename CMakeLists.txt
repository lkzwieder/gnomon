cmake_minimum_required(VERSION 3.21)
project(gnomon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB gnomon_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM gnomon_sources ${CMAKE_SOURCE_DIR}/src/main.cpp ${CMAKE_SOURCE_DIR}/src/browserhost.cpp)
add_library(gnomon_core STATIC ${gnomon_sources})
target_include_directories(gnomon_core PUBLIC src)
target_link_libraries(gnomon_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(gnomon_core PUBLIC -Wall -Wextra)

add_executable(gnomon src/main.cpp src/resources.qrc)
target_link_libraries(gnomon PRIVATE gnomon_core)
target_compile_definitions(gnomon PRIVATE GNOMON_SOURCE_SHARE="${CMAKE_SOURCE_DIR}/share")

add_executable(gnomon-browser-host src/browserhost.cpp)
target_link_libraries(gnomon-browser-host PRIVATE Qt6::Core Qt6::Network)
target_compile_options(gnomon-browser-host PRIVATE -Wall -Wextra)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(gnomon_tests tests/gnomon_tests.cpp src/resources.qrc)
target_link_libraries(gnomon_tests PRIVATE gnomon_core Qt6::Test)
add_test(NAME gnomon_tests COMMAND gnomon_tests)
set_tests_properties(gnomon_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS gnomon gnomon-browser-host RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY share/browser-extension DESTINATION ${CMAKE_INSTALL_DATADIR}/gnomon)
install(FILES share/gnomon.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/gnomon.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES share/gnomon-tracker.service DESTINATION ${CMAKE_INSTALL_DATADIR}/systemd/user)
install(FILES LICENSE THIRD_PARTY_NOTICES DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/gnomon)
