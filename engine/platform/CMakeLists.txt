# eb_platform: the engine's platform layer on sokol (EB_BACKEND=sokol, see README.md).
#   eb_platform_objs  its objects; the engine libraries build them in, so the editor and a game
#                  module share one copy of its state (the window, the GPU objects)
#   eb_platform       an INTERFACE target: raylib's headers and the system libraries sokol needs
file(GLOB RLCOMPAT_SOURCES CONFIGURE_DEPENDS src/*.c)
set(SOKOL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/sokol)

# The GPU API: OpenGL 4.3 everywhere, or Direct3D 11 on Windows (shaders are then HLSL: the
# engine's own pick their HLSL source when RLC_HLSL is defined)
set(EB_GFX gl CACHE STRING "GPU API: gl, or d3d11 (Windows)")
set_property(CACHE EB_GFX PROPERTY STRINGS gl d3d11)
if(EB_GFX STREQUAL "d3d11" AND NOT WIN32)
    message(FATAL_ERROR "EB_GFX=d3d11 needs Windows")
endif()

add_library(eb_platform INTERFACE)
target_include_directories(eb_platform INTERFACE include)
target_compile_definitions(eb_platform INTERFACE EB_BACKEND_SOKOL SOKOL_NO_ENTRY)   # main() is ours; RLC_Run calls sapp_run
if(EB_GFX STREQUAL "d3d11")
    target_compile_definitions(eb_platform INTERFACE SOKOL_D3D11 RLC_HLSL)
else()
    target_compile_definitions(eb_platform INTERFACE SOKOL_GLCORE)
endif()
if(MSVC)
    # <stdatomic.h> (rl_audio_play.c, jobs.h, used by games too): Visual Studio 2022 17.5 or newer.
    # The C runtime's "unsafe" warnings (sprintf, fopen...) are off: this code is portable C11.
    target_compile_options(eb_platform INTERFACE /experimental:c11atomics)
    target_compile_definitions(eb_platform INTERFACE _CRT_SECURE_NO_WARNINGS)
endif()
if(WIN32)
    target_link_libraries(eb_platform INTERFACE kernel32 user32 shell32 gdi32 ole32)
    if(EB_GFX STREQUAL "d3d11")
        target_link_libraries(eb_platform INTERFACE d3d11 dxgi)
    else()
        target_link_libraries(eb_platform INTERFACE opengl32)
    endif()
else()
    find_package(X11 REQUIRED)
    find_package(OpenGL REQUIRED)
    target_link_libraries(eb_platform INTERFACE X11::X11 X11::Xi X11::Xcursor OpenGL::GL pulse-simple pulse ${CMAKE_DL_LIBS} Threads::Threads m)
endif()

add_library(eb_platform_objs OBJECT ${RLCOMPAT_SOURCES})
set_target_properties(eb_platform_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(eb_platform_objs PUBLIC eb_platform)
target_include_directories(eb_platform_objs PRIVATE src external ../include ${SOKOL_DIR} ../third_party/stb ../third_party/cgltf)
# sokol's and the audio decoders' implementations are vendored code: not ours to keep warning-free
if(MSVC)
    target_compile_options(eb_platform_objs PRIVATE /W4)
    set_source_files_properties(src/rl_sokol.c src/rl_audio_libs.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    target_compile_options(eb_platform_objs PRIVATE -Wall -Wextra)
    set_source_files_properties(src/rl_sokol.c src/rl_audio_libs.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

# A window that clears to a changing colour and logs input; Esc or 5 seconds closes it.
# Needs a display, so it is not one of the ctest tests.
add_executable(eb_platform_smoke tests/smoke.c $<TARGET_OBJECTS:eb_platform_objs> $<TARGET_OBJECTS:render_objs>)
if(NOT MSVC)
    target_compile_options(eb_platform_smoke PRIVATE -Wall -Wextra)
endif()
target_link_libraries(eb_platform_smoke PRIVATE eb_platform)
