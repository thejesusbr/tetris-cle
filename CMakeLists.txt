cmake_minimum_required(VERSION 3.16)
project(tetris-cle
  VERSION 0.2.0
  DESCRIPTION "Play Tetris in your terminal!"
  LANGUAGES CXX)

include(CTest)
enable_testing()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

# Build the OpenTUI native core (Zig). This downloads a portable Zig
# toolchain on first configure if one isn't already available.
include(BuildOpenTUI)

add_executable(tetris-cle
  src/main.cpp
  src/engine/Tetromino.cpp
  src/engine/Field.cpp
  src/engine/Engine.cpp
  src/ui/NcursesView.cpp
  src/ui/OpenTuiView.cpp
)
target_include_directories(tetris-cle PRIVATE include)
target_compile_features(tetris-cle PRIVATE cxx_std_17)

find_library(LIBRARY_NCURSESW ncursesw)
if(LIBRARY_NCURSESW)
  target_link_libraries(tetris-cle PRIVATE ${LIBRARY_NCURSESW})
else()
  MESSAGE( FATAL "This program depends on ncursesw." )
endif()

target_link_libraries(tetris-cle PRIVATE OpenTUI::opentui)

# ------------------------------------------------------------------ #
# Smoke-test binary: validates that the OpenTUI shared library can be
# linked from C++ and that a couple of C ABI symbols are reachable.
# The real OpenTuiView integration lands in a follow-up step.
# ------------------------------------------------------------------ #
add_executable(tetris-opentui-smoke src/ui/opentui_smoke.cpp)
target_include_directories(tetris-opentui-smoke PRIVATE include)
target_compile_features(tetris-opentui-smoke PRIVATE cxx_std_17)
target_link_libraries(tetris-opentui-smoke PRIVATE OpenTUI::opentui)

set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})
include(CPack)
