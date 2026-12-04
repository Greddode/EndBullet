# EndBullet Editor: the engine's own editing application. It uses only the engine's public
# headers, plus raygui (third_party/raygui.h, zlib licence) for its interface, which is moving
# to Nuklear (third_party/nuklear.h, MIT or public domain; sokol_nuklear.h, zlib) drawn with sokol_gfx.
file(GLOB EDITOR_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
add_executable(ebeditor ${EDITOR_SOURCES})
# New projects get starter code from editor/templates and build against this engine.
target_compile_definitions(ebeditor PRIVATE EB_SOURCE_DIR="${EndBullet_SOURCE_DIR}")

# The UI font, Inter (SIL Open Font License: editor/fonts/Inter-OFL.txt), built into the editor.
include(${CMAKE_CURRENT_SOURCE_DIR}/fonts/embed.cmake)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/fonts/Inter-Medium.ttf ${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font.h ui_font)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party
                           ${CMAKE_CURRENT_SOURCE_DIR}/../engine/third_party/sokol)
target_link_libraries(ebeditor PRIVATE engine_shared ${CMAKE_DL_LIBS})

if (MSVC)
    set_source_files_properties(nuklear_impl.c PROPERTIES COMPILE_OPTIONS "/w")
    target_compile_options(ebeditor PRIVATE /W4)
else()
    set_source_files_properties(nuklear_impl.c PROPERTIES COMPILE_OPTIONS "-w")
    target_compile_options(ebeditor PRIVATE -Wall -Wextra)
endif()

if (WIN32)
    target_link_options(ebeditor PRIVATE -static $<$<CONFIG:Release>:-mwindows>)
endif()
