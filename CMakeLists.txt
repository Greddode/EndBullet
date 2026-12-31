cmake_minimum_required(VERSION 3.20)
# The one place the version number is set (engine, editor, exported games; it becomes
# engine/version.h). Bump it for a release, set PKGBUILD's pkgver to match, then tag v<version>:
# the release workflow refuses a tag that differs from this.
project(EndBullet VERSION 0.4.4 LANGUAGES C)

# EndBullet Engine and its editor. Builds on its own, or inside a game's build
# (add_subdirectory) where the game adds its own targets next to these.
if (CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(EB_TOP_LEVEL ON)
else()
    set(EB_TOP_LEVEL OFF)
endif()
option(EB_BUILD_EDITOR "Build the EndBullet Editor (ebeditor)" ON)
option(EB_BUILD_TESTS  "Build the engine tests"                  ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if (EB_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

# The platform under the engine: sokol (sokol_app, sokol_gfx), through engine/platform, which
# gives the engine, the editor and games the platform API (window, input, audio, math, files,
# drawing) on it. `raylib` is the old name of that target, kept so existing games and add-ons
# link unchanged.
find_package(Threads REQUIRED)
add_subdirectory(engine/platform ${CMAKE_BINARY_DIR}/eb_platform)
add_library(raylib ALIAS eb_platform)
# eb_render, the rendering interface eb_platform and the engine draw through (render.h)
add_subdirectory(engine/render ${CMAKE_BINARY_DIR}/render)

# Built at build/engine and build/editor whether this is the top project or not,
# so tools and docs can name one place.
add_subdirectory(engine ${CMAKE_BINARY_DIR}/engine)
if (EB_BUILD_TESTS)
    enable_testing()
    add_subdirectory(engine/tests ${CMAKE_BINARY_DIR}/engine/tests)
endif()
if (EB_BUILD_EDITOR)
    add_subdirectory(editor ${CMAKE_BINARY_DIR}/editor)
endif()

# The plugin store's automatic review has tests of its own (packaging/store)
find_program(EB_PYTHON NAMES python3 python)
if (EB_PYTHON AND EB_BUILD_TESTS AND UNIX)
    add_test(NAME plugin_review COMMAND ${EB_PYTHON} ${CMAKE_SOURCE_DIR}/packaging/store/test_review.py)
endif()
