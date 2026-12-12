# EndBullet Editor: the engine's own editing application. It uses only the engine's public
# headers, plus Nuklear (third_party/nuklear.h, MIT or public domain) for its interface, drawn
# with sokol_gfx through sokol_nuklear (third_party/sokol_nuklear.h, zlib).
file(GLOB EDITOR_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
add_executable(ebeditor ${EDITOR_SOURCES})
# New projects get starter code from editor/templates and build against this engine.
target_compile_definitions(ebeditor PRIVATE EB_SOURCE_DIR="${EndBullet_SOURCE_DIR}")

# The UI font, Inter (SIL Open Font License: engine/fonts/Inter-OFL.txt), built into the editor.
include(${CMAKE_CURRENT_SOURCE_DIR}/../engine/fonts/embed.cmake)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/../engine/fonts/Inter-Medium.ttf ${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font.h ui_font)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party
                           ${CMAKE_CURRENT_SOURCE_DIR}/../engine/third_party/sokol)
target_link_libraries(ebeditor PRIVATE engine_shared ${CMAKE_DL_LIBS})

if (MSVC)
    set_source_files_properties(nuklear_impl.c PROPERTIES COMPILE_OPTIONS "/w")
    target_compile_options(ebeditor PRIVATE /W4 /wd5287)   # C5287: Nuklear's API ORs flags of different enum types
else()
    set_source_files_properties(nuklear_impl.c PROPERTIES COMPILE_OPTIONS "-w")
    target_compile_options(ebeditor PRIVATE -Wall -Wextra)
endif()

if (WIN32 AND NOT MSVC)                                   # MinGW flags; MSVC builds a console program
    target_link_options(ebeditor PRIVATE -static $<$<CONFIG:Release>:-mwindows>)
endif()

# Tests for editor modules that stand on their own (editor/tests/test_*.c, each with the
# module it tests: test_<module>.c builds with <module>.c, and with the modules listed in
# EDITOR_TEST_USES_<module>).
set(EDITOR_TEST_USES_entity_delta entity_record.c)
set(EDITOR_TEST_USES_scene_cmd command.c entity_record.c)
if (EB_BUILD_TESTS)
    file(GLOB EDITOR_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.c)
    foreach(src ${EDITOR_TESTS})
        get_filename_component(name ${src} NAME_WE)
        string(REPLACE "test_" "" module ${name})
        set(uses "")
        foreach(dep ${EDITOR_TEST_USES_${module}})
            list(APPEND uses ${CMAKE_CURRENT_SOURCE_DIR}/${dep})
        endforeach()
        add_executable(editor_${name} ${src} ${CMAKE_CURRENT_SOURCE_DIR}/${module}.c ${uses})
        target_include_directories(editor_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
                                   ${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests)
        target_link_libraries(editor_${name} PRIVATE engine)
        target_compile_definitions(editor_${name} PRIVATE EB_SOURCE_DIR="${EndBullet_SOURCE_DIR}")
        if (MSVC)
            target_compile_options(editor_${name} PRIVATE /W4)
        else()
            target_compile_options(editor_${name} PRIVATE -Wall -Wextra)
        endif()
        add_test(NAME editor_${name} COMMAND editor_${name})
    endforeach()
endif()

# The built-in game, for projects with no C code of their own (project_template.h): the
# template game, built once from editor/templates as
#   ebgame          the module Play loads (next to ebeditor)
#   player/ebplayer the program Export ships, named after the project
set(NAME "EndBullet Game")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/templates/game.c.in ${CMAKE_CURRENT_BINARY_DIR}/builtin/game.c @ONLY)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/templates/main.c.in ${CMAKE_CURRENT_BINARY_DIR}/builtin/main.c @ONLY)
add_library(ebgame MODULE ${CMAKE_CURRENT_BINARY_DIR}/builtin/game.c)
target_link_libraries(ebgame PRIVATE engine_shared)
set_target_properties(ebgame PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
add_executable(ebplayer ${CMAKE_CURRENT_BINARY_DIR}/builtin/main.c ${CMAKE_CURRENT_BINARY_DIR}/builtin/game.c)
target_link_libraries(ebplayer PRIVATE engine)
set_target_properties(ebplayer PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/player)
foreach(t ebgame ebplayer)
    if (MSVC)
        target_compile_options(${t} PRIVATE /W4)
    else()
        target_compile_options(${t} PRIVATE -Wall -Wextra)
    endif()
endforeach()
if (WIN32 AND NOT MSVC)
    target_link_options(ebplayer PRIVATE -static $<$<CONFIG:Release>:-mwindows>)
    target_link_options(ebgame PRIVATE -static-libgcc)
endif()
add_dependencies(ebeditor ebgame ebplayer)            # Play and Export use them
