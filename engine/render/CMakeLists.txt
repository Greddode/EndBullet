# eb_render (engine/include/engine/render.h): the rendering interface on sokol_gfx. Its
# objects go into the engine libraries (and eb_platform's smoke test), like eb_platform's.
file(GLOB RENDER_SOURCES CONFIGURE_DEPENDS src/*.c)
add_library(render_objs OBJECT ${RENDER_SOURCES})
set_target_properties(render_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(render_objs PUBLIC eb_platform)          # raylib.h's math types, the GPU API defines
target_include_directories(render_objs PRIVATE src ../include ../third_party/sokol)
# render_sokol.c holds sokol_gfx's implementation: vendored code, not ours to keep warning-free
if(MSVC)
    target_compile_options(render_objs PRIVATE /W4)
    set_source_files_properties(src/render_sokol.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    target_compile_options(render_objs PRIVATE -Wall -Wextra)
    set_source_files_properties(src/render_sokol.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
