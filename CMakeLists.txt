cmake_minimum_required(VERSION 3.21)
project(argus LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
find_package(SQLite3 REQUIRED)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB argus_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM argus_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(argus_core STATIC ${argus_sources})
target_include_directories(argus_core PUBLIC src)
if(TARGET SQLite3::SQLite3)
  set(ARGUS_SQLITE_TARGET SQLite3::SQLite3)
else()
  set(ARGUS_SQLITE_TARGET SQLite::SQLite3)
endif()
target_link_libraries(argus_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus ${ARGUS_SQLITE_TARGET})
target_compile_options(argus_core PUBLIC -Wall -Wextra)

add_executable(argus src/main.cpp src/resources.qrc)
target_link_libraries(argus PRIVATE argus_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(argus_tests tests/argus_tests.cpp src/resources.qrc)
target_link_libraries(argus_tests PRIVATE argus_core Qt6::Test)
add_test(NAME argus_tests COMMAND argus_tests)
set_tests_properties(argus_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS argus RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/argus.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/argus.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/argus)
