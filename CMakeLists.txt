cmake_minimum_required(VERSION 3.21)
project(kook LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but the entry points, shared by the app, the helper and the tests,
# so each source compiles once and a new file in src/ needs no line here.
file(GLOB kook_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM kook_sources
  ${CMAKE_SOURCE_DIR}/src/main.cpp
  ${CMAKE_SOURCE_DIR}/src/helper_main.cpp)
add_library(kook_core STATIC ${kook_sources})
target_include_directories(kook_core PUBLIC src)
target_link_libraries(kook_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(kook_core PUBLIC -Wall -Wextra)

add_executable(kook src/main.cpp src/resources.qrc)
target_link_libraries(kook PRIVATE kook_core)

# The half that holds CAP_SYS_PTRACE. Installed beside the app; a package (or
# scripts/enable-memory-access.sh) gives it the capability once.
add_executable(kook-helper src/helper_main.cpp)
target_link_libraries(kook-helper PRIVATE kook_core)

# A child process the tests read and write, the way kook reads a game.
add_executable(kook_target tests/target_main.cpp)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(kook_tests tests/kook_tests.cpp src/resources.qrc)
target_link_libraries(kook_tests PRIVATE kook_core Qt6::Test)
add_dependencies(kook_tests kook_target kook-helper)
add_test(NAME kook_tests COMMAND kook_tests)
set_tests_properties(kook_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS kook kook-helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/kook.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/kook.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kook)