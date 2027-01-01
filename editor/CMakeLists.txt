# EndBullet Editor: the engine's own editing application. It uses only the engine's public
# headers, plus Nuklear (third_party/nuklear.h, MIT or public domain) for its interface, drawn
# with sokol_gfx through sokol_nuklear (third_party/sokol_nuklear.h, zlib).
# Sources live in one folder per part: app, undo, scene, assets, viewport, script, ui, addons
# (the add-on system), addons/mesh_tool (the built-in mesh tool add-on)
set(EDITOR_FOLDERS app undo scene assets viewport script ui addons addons/mesh_tool)
set(EDITOR_SOURCES "")
foreach(dir ${EDITOR_FOLDERS})
    file(GLOB dir_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.c)
    list(APPEND EDITOR_SOURCES ${dir_sources})
endforeach()
add_executable(ebeditor ${EDITOR_SOURCES})
# New projects get starter code from editor/templates and build against this engine.
target_compile_definitions(ebeditor PRIVATE EB_SOURCE_DIR="${EndBullet_SOURCE_DIR}")

# The UI font, Inter (SIL Open Font License: engine/fonts/Inter-OFL.txt), built into the editor.
include(${CMAKE_CURRENT_SOURCE_DIR}/../engine/fonts/embed.cmake)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/../engine/fonts/Inter-Medium.ttf ${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font.h ui_font)
# The script API's list (engine/api), for the Lua editor's completion and warnings: made by the engine's build
set(EDITOR_API_JSON ${CMAKE_BINARY_DIR}/engine/generated/api.json)
add_custom_target(editor_api_json
    COMMAND ${CMAKE_COMMAND} -DINPUT=${EDITOR_API_JSON} -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/api_json.h -DNAME=api_json
            -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_bytes.cmake
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/api_json.h
    COMMENT "Embedding api.json in the editor" VERBATIM)
add_dependencies(editor_api_json engine_script_bindings)
add_dependencies(ebeditor editor_api_json)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(ebeditor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party
                           ${CMAKE_CURRENT_SOURCE_DIR}/../engine/third_party/sokol)
target_link_libraries(ebeditor PRIVATE engine_shared ${CMAKE_DL_LIBS})

if (MSVC)
    set_source_files_properties(ui/nuklear_impl.c PROPERTIES COMPILE_OPTIONS "/w")
    target_compile_options(ebeditor PRIVATE /W4 /wd5287)   # C5287: Nuklear's API ORs flags of different enum types
else()
    set_source_files_properties(ui/nuklear_impl.c PROPERTIES COMPILE_OPTIONS "-w")
    target_compile_options(ebeditor PRIVATE -Wall -Wextra)
endif()

if (WIN32 AND NOT MSVC)                                   # MinGW flags; MSVC builds a console program
    target_link_options(ebeditor PRIVATE -static $<$<CONFIG:Release>:-mwindows>)
endif()

# Tests for editor modules that stand on their own (editor/tests/test_*.c, each with the
# module it tests: test_<module>.c builds with <module>.c, and with the modules listed in
# EDITOR_TEST_USES_<module>, found in whichever folder holds them).
set(EDITOR_TEST_USES_palette actions.c)
set(EDITOR_TEST_USES_lua_ide lua_api.c)
set(EDITOR_TEST_USES_entity_delta entity_record.c)
set(EDITOR_TEST_USES_scene_cmd command.c entity_record.c)
set(EDITOR_TEST_USES_addon_trust addon_pack.c addon_loader.c)
set(EDITOR_TEST_USES_addon_pack addon_loader.c)
set(EDITOR_TEST_USES_build_runner child_process.c)
set(EDITOR_TEST_USES_native_scripts child_process.c native_types.c toolchains.c)
set(EDITOR_TEST_USES_lua_addon addon_pack.c addon_loader.c)
function(editor_source out file)
    foreach(dir ${EDITOR_FOLDERS})
        if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${file})
            set(${out} ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${file} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "editor: no ${file} in ${EDITOR_FOLDERS}")
endfunction()
if (EB_BUILD_TESTS)
    file(GLOB EDITOR_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.c)
    foreach(src ${EDITOR_TESTS})
        get_filename_component(name ${src} NAME_WE)
        string(REPLACE "test_" "" module ${name})
        if (module STREQUAL "native_rust")                    # a second test of that file
            set(module native_scripts)
        endif()
        set(uses "")
        foreach(dep ${EDITOR_TEST_USES_${module}})
            editor_source(dep_path ${dep})
            list(APPEND uses ${dep_path})
        endforeach()
        editor_source(module_path ${module}.c)
        add_executable(editor_${name} ${src} ${module_path} ${uses})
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
        set_tests_properties(editor_${name} PROPERTIES TIMEOUT 300)     # one that hangs fails soon, with what it wrote
        if (name STREQUAL "test_native_scripts" AND TARGET ebnative_cpp_files)
            add_dependencies(editor_${name} ebnative_cpp_files)
        endif()
        if (name STREQUAL "test_native_rust" AND TARGET ebnative_rust_files)
            add_dependencies(editor_${name} ebnative_rust_files)
        endif()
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
if (TARGET ebscript_js)
    add_dependencies(ebeditor ebscript_js ebscript_py)            # the runtimes folder next to the editor's
endif()
if (TARGET ebnative_cpp_files)
    add_dependencies(ebeditor ebnative_cpp_files ebnative_rust_files)
endif()

# Native add-ons (addons/addon_api.h): eb_add_addon(<name> <source file>...) builds <name>.so / <name>.dll next to the
# editor. The headers are the editor's and the engine's; an add-on reaches the editor through the EditorAPI, and links
# engine_shared for engine and raylib functions it calls itself (as a game module does).
function(eb_add_addon name)
    add_library(${name} MODULE ${ARGN})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party
        $<TARGET_PROPERTY:engine_shared,INTERFACE_INCLUDE_DIRECTORIES> $<TARGET_PROPERTY:eb_platform,INTERFACE_INCLUDE_DIRECTORIES>)
    target_link_libraries(${name} PRIVATE engine_shared)
    set_target_properties(${name} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
    if (MSVC)
        target_compile_options(${name} PRIVATE /W4 /wd5287)      # 5287: the UI library compares different enums
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
    if (WIN32 AND NOT MSVC)
        target_link_options(${name} PRIVATE -static-libgcc)
    endif()
endfunction()
# The examples: hello_addon (an action and a component) and row_tool (a panel and a viewport tool). The add-on loader's
# test loads hello_addon. Copy one with an addon.json into a project's addons/<id>/ to try it.
eb_add_addon(hello_addon ${CMAKE_CURRENT_SOURCE_DIR}/addons/example/hello_addon.c)
eb_add_addon(row_tool ${CMAKE_CURRENT_SOURCE_DIR}/addons/example/row_tool.c ${CMAKE_CURRENT_SOURCE_DIR}/addons/example/row_tool_nk.c)
if (MSVC)
    set_source_files_properties(addons/example/row_tool_nk.c PROPERTIES COMPILE_OPTIONS "/w")      # Nuklear's code builds without warning flags
else()
    set_source_files_properties(addons/example/row_tool_nk.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
if (EB_BUILD_TESTS)
    add_dependencies(editor_test_addon_loader hello_addon)
    target_compile_definitions(editor_test_addon_loader PRIVATE HELLO_ADDON="$<TARGET_FILE:hello_addon>")
endif()
