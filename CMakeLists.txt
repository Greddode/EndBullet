cmake_minimum_required(VERSION 3.20)
# The one place the version number is set (engine, editor, exported games; it becomes
# engine/version.h). Bump it for a release, set PKGBUILD's pkgver to match, then tag v<version>:
# the release workflow refuses a tag that differs from this.
project(EndBullet VERSION 0.5.0 LANGUAGES C)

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

# Size (GCC, Clang, MinGW): one section per function and variable, so the linker can drop what a
# game never calls (-Wl,--gc-sections on the player, editor/CMakeLists.txt), and -O2 in Release
# rather than CMake's -O3: about 15% less code, and the CPU benchmarks (bench_stress, bench_nav)
# run no slower. Set before the subdirectories so the engine, Lua, rlcompat and render all get it.
if (NOT MSVC)
    add_compile_options(-ffunction-sections)
    if (NOT WIN32)
        # MinGW puts zero-filled variables of such sections into .data, which writes their zeros
        # into the .exe (+5 MB), so there only functions get sections
        add_compile_options(-fdata-sections)
    endif()
    string(REPLACE "-O3" "-O2" CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
endif()

# The platform under the engine: sokol (sokol_app, sokol_gfx), through engine/rlcompat, which
# gives the engine, the editor and games raylib's API on it. `raylib` names that target, so
# code written against raylib links unchanged.
find_package(Threads REQUIRED)
add_subdirectory(engine/rlcompat ${CMAKE_BINARY_DIR}/rlcompat)
add_library(raylib ALIAS rlcompat)
# eb_render, the rendering interface rlcompat and the engine draw through (render.h)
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
