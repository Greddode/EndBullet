# The raylib compatibility layer on sokol (EB_BACKEND=sokol, see README.md).
#   rlcompat_objs  its objects; the engine libraries build them in, so the editor and a game
#                  module share one copy of its state (the window, the GPU objects)
#   rlcompat       an INTERFACE target: raylib's headers and the system libraries sokol needs
file(GLOB RLCOMPAT_SOURCES CONFIGURE_DEPENDS src/*.c)
set(SOKOL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/sokol)

# The GPU API: OpenGL 4.3 everywhere, or Direct3D 11 on Windows (shaders are then HLSL: the
# engine's own pick their HLSL source when RLC_HLSL is defined)
set(EB_GFX gl CACHE STRING "GPU API: gl, or d3d11 (Windows)")
set_property(CACHE EB_GFX PROPERTY STRINGS gl d3d11)
if(EB_GFX STREQUAL "d3d11" AND NOT WIN32)
    message(FATAL_ERROR "EB_GFX=d3d11 needs Windows")
endif()

add_library(rlcompat INTERFACE)
target_include_directories(rlcompat INTERFACE include)
target_compile_definitions(rlcompat INTERFACE EB_BACKEND_SOKOL SOKOL_NO_ENTRY)   # main() is ours; RLC_Run calls sapp_run
if(EB_GFX STREQUAL "d3d11")
    target_compile_definitions(rlcompat INTERFACE SOKOL_D3D11 RLC_HLSL)
else()
    target_compile_definitions(rlcompat INTERFACE SOKOL_GLCORE)
endif()
if(MSVC)
    # <stdatomic.h> (rl_audio_play.c, jobs.h, used by games too): Visual Studio 2022 17.5 or newer.
    # The C runtime's "unsafe" warnings (sprintf, fopen...) are off: this code is portable C11.
    target_compile_options(rlcompat INTERFACE /experimental:c11atomics)
    target_compile_definitions(rlcompat INTERFACE _CRT_SECURE_NO_WARNINGS)
endif()
if(WIN32)
    target_link_libraries(rlcompat INTERFACE kernel32 user32 shell32 gdi32 ole32)
    if(EB_GFX STREQUAL "d3d11")
        target_link_libraries(rlcompat INTERFACE d3d11 dxgi)
    else()
        target_link_libraries(rlcompat INTERFACE opengl32)
    endif()
else()
    find_package(X11 REQUIRED)
    find_package(OpenGL REQUIRED)
    target_link_libraries(rlcompat INTERFACE X11::X11 X11::Xi X11::Xcursor OpenGL::GL pulse-simple pulse ${CMAKE_DL_LIBS} Threads::Threads m)
endif()

add_library(rlcompat_objs OBJECT ${RLCOMPAT_SOURCES})
set_target_properties(rlcompat_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(rlcompat_objs PUBLIC rlcompat)
target_include_directories(rlcompat_objs PRIVATE src external ../include ${SOKOL_DIR} ../third_party/stb ../third_party/cgltf)
# sokol's and the audio decoders' implementations are vendored code: not ours to keep warning-free
if(MSVC)
    target_compile_options(rlcompat_objs PRIVATE /W4)
    set_source_files_properties(src/rl_sokol.c src/rl_audio_libs.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    target_compile_options(rlcompat_objs PRIVATE -Wall -Wextra)
    set_source_files_properties(src/rl_sokol.c src/rl_audio_libs.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

# A window that clears to a changing colour and logs input; Esc or 5 seconds closes it.
# Needs a display, so it is not one of the ctest tests.
add_executable(rlcompat_smoke tests/smoke.c $<TARGET_OBJECTS:rlcompat_objs> $<TARGET_OBJECTS:render_objs>)
if(NOT MSVC)
    target_compile_options(rlcompat_smoke PRIVATE -Wall -Wextra)
endif()
target_link_libraries(rlcompat_smoke PRIVATE rlcompat)
