file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS src/*.c)
file(GLOB ENGINE_HEADERS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/engine/*.h)
find_package(Threads REQUIRED)

# Lua (third_party/lua, an object library) and the generator of the Lua bindings
add_subdirectory(third_party/lua)
# EB_BINDGEN: a bindings generator built for the build machine, for cross-compiling with no
# emulator to run the one built here (packaging/windows/build.sh)
set(EB_BINDGEN "" CACHE FILEPATH "eb_bindgen built for the build machine (empty: build it here)")
if (EB_BINDGEN)
    set(BINDGEN_COMMAND ${EB_BINDGEN})
elseif (NOT TARGET eb_bindgen)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/tools/bindgen ${CMAKE_BINARY_DIR}/tools/bindgen)
endif()
if (NOT EB_BINDGEN)
    set(BINDGEN_COMMAND eb_bindgen)
endif()

# Lua glue for every EB_SCRIPT function in the public headers (see script_bind.h).
# One custom target makes it, so the two engine builds never write it at the same time.
set(SCRIPT_BINDINGS ${CMAKE_CURRENT_BINARY_DIR}/generated/script_bindings.c)
add_custom_command(
    OUTPUT  ${SCRIPT_BINDINGS}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
    COMMAND ${BINDGEN_COMMAND} ${SCRIPT_BINDINGS} ${ENGINE_HEADERS}
    DEPENDS ${BINDGEN_COMMAND} ${ENGINE_HEADERS}
    COMMENT "Generating Lua bindings"
    VERBATIM)
add_custom_target(engine_script_bindings DEPENDS ${SCRIPT_BINDINGS})

# Vendored libraries (cgltf, stb_image, ufbx for FBX), compiled in one file that is not ours
# to keep warning-free.
if(MSVC)
    set_source_files_properties(src/third_party/asset_libs.c third_party/ufbx/ufbx.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(src/third_party/asset_libs.c third_party/ufbx/ufbx.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

# The UI's built-in font (gui_draw.c): Inter, SIL Open Font License (fonts/Inter-OFL.txt)
include(${CMAKE_CURRENT_SOURCE_DIR}/fonts/embed.cmake)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/fonts/Inter-Medium.ttf ${CMAKE_CURRENT_BINARY_DIR}/generated/gui_font.h gui_font)

# The content registry's Lua part (content.c), embedded as bytes
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/content.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/content_lua.h content_lua)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/grid.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/grid_lua.h grid_lua)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/pieces.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/pieces_lua.h pieces_lua)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/gameplay.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/gameplay_lua.h gameplay_lua)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/widgets.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/widgets_lua.h widgets_lua)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/ai.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/ai_lua.h ai_lua)

# engine/version.h, with the version from the top CMakeLists.txt (EB_VERSION_STRING...)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/include/engine/version.h @ONLY)

# The engine is built two ways from the same sources:
#   engine         a static library: linked into a shipped game, one self-contained program
#   engine_shared  a shared library: the editor and the game module it loads both use this
#                  ONE copy, so they share the engine's state (shaders, the loaded terrain...)
# Both contain Lua and the generated bindings.
function(engine_target name kind)
    add_library(${name} ${kind} ${ENGINE_SOURCES} third_party/ufbx/ufbx.c ${SCRIPT_BINDINGS} $<TARGET_OBJECTS:lua_core>
                $<TARGET_OBJECTS:rlcompat_objs> $<TARGET_OBJECTS:render_objs>)
    add_dependencies(${name} engine_script_bindings)
    target_include_directories(${name} PUBLIC include ${CMAKE_CURRENT_BINARY_DIR}/generated/include)
    target_include_directories(${name} PUBLIC src/third_party/cjson)
    target_include_directories(${name} PUBLIC third_party/lua/src)   # lua.h, for code that adds its own Lua functions
    target_include_directories(${name} PRIVATE src)                  # script_internal.h, for the generated glue
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)   # gui_font.h
    target_include_directories(${name} PRIVATE third_party/cgltf third_party/stb third_party/ufbx)   # asset importers
    target_link_libraries(${name} PUBLIC raylib Threads::Threads)   # jobs.c, thread.c
    if(WIN32)
        target_link_libraries(${name} PUBLIC ws2_32)
    else()
        target_link_libraries(${name} PUBLIC m)
    endif()
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4)
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
endfunction()

engine_target(engine STATIC)
engine_target(engine_shared SHARED)
set_target_properties(engine_shared PROPERTIES OUTPUT_NAME ebengine WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_compile_definitions(engine_shared PRIVATE EB_EXPORT_DATA INTERFACE EB_IMPORT_DATA)   # its data (reflect.h: EB_DATA)
# MinGW exports only the dllexport symbols once any exist (cJSON marks its own), so ask for all
if (WIN32 AND NOT MSVC)
    target_link_options(engine_shared PRIVATE -Wl,--export-all-symbols)
endif()
# A game module linked against it must not use anything that is not there: raylib.h declares
# functions rlcompat does not have yet, and the module should fail to build, not to load.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(engine_shared INTERFACE -Wl,--no-undefined)
endif()
