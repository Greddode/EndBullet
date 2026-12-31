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
# The same run writes api.json: every function scripts can call, described (api/README.md).
file(GLOB SCRIPT_API_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/api/*.api)
set(SCRIPT_BINDINGS ${CMAKE_CURRENT_BINARY_DIR}/generated/script_bindings.c)
set(SCRIPT_API_JSON ${CMAKE_CURRENT_BINARY_DIR}/generated/api.json)
set(SCRIPT_API_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/script_api.h)     # for the languages in languages/
set(SCRIPT_API_TYPES ${CMAKE_CURRENT_BINARY_DIR}/generated/endbullet.d.ts)      # for editors
set(SCRIPT_API_PYTHON_TYPES ${CMAKE_CURRENT_BINARY_DIR}/generated/endbullet.pyi)
set(SCRIPT_API_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/cpp/endbullet_api.hpp ${CMAKE_CURRENT_BINARY_DIR}/generated/cpp/endbullet_api.cpp)
set(SCRIPT_API_RUST ${CMAKE_CURRENT_BINARY_DIR}/generated/rust/endbullet_api.rs)
add_custom_command(
    OUTPUT  ${SCRIPT_BINDINGS} ${SCRIPT_API_JSON} ${SCRIPT_API_HEADER} ${SCRIPT_API_TYPES} ${SCRIPT_API_PYTHON_TYPES} ${SCRIPT_API_CPP} ${SCRIPT_API_RUST}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated/cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/rust
    COMMAND ${BINDGEN_COMMAND} ${SCRIPT_BINDINGS} ${SCRIPT_API_JSON} ${SCRIPT_API_HEADER} ${SCRIPT_API_TYPES} ${SCRIPT_API_PYTHON_TYPES} ${SCRIPT_API_CPP} ${SCRIPT_API_RUST} ${ENGINE_HEADERS} ${SCRIPT_API_FILES}
    DEPENDS ${BINDGEN_COMMAND} ${ENGINE_HEADERS} ${SCRIPT_API_FILES}
    COMMENT "Generating Lua bindings and api.json"
    VERBATIM)
add_custom_target(engine_script_bindings DEPENDS ${SCRIPT_BINDINGS} ${SCRIPT_API_JSON} ${SCRIPT_API_HEADER} ${SCRIPT_API_TYPES} ${SCRIPT_API_PYTHON_TYPES} ${SCRIPT_API_CPP} ${SCRIPT_API_RUST})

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
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/lua/strategy.lua ${CMAKE_CURRENT_BINARY_DIR}/generated/strategy_lua.h strategy_lua)

# engine/version.h, with the version from the top CMakeLists.txt (EB_VERSION_STRING...)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/include/engine/version.h @ONLY)

# The engine is built two ways from the same sources:
#   engine         a static library: linked into a shipped game, one self-contained program
#   engine_shared  a shared library: the editor and the game module it loads both use this
#                  ONE copy, so they share the engine's state (shaders, the loaded terrain...)
# Both contain Lua and the generated bindings.
function(engine_target name kind)
    add_library(${name} ${kind} ${ENGINE_SOURCES} third_party/ufbx/ufbx.c ${SCRIPT_BINDINGS} $<TARGET_OBJECTS:lua_core>
                $<TARGET_OBJECTS:eb_platform_objs> $<TARGET_OBJECTS:render_objs>)
    add_dependencies(${name} engine_script_bindings)
    target_include_directories(${name} PUBLIC include ${CMAKE_CURRENT_BINARY_DIR}/generated/include)
    target_include_directories(${name} PUBLIC src/third_party/cjson)
    target_include_directories(${name} PUBLIC third_party/lua/src)   # lua.h, for code that adds its own Lua functions
    target_include_directories(${name} PRIVATE src)                  # script_internal.h, for the generated glue
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)   # gui_font.h
    target_include_directories(${name} PRIVATE third_party/cgltf third_party/stb third_party/ufbx)   # asset importers
    target_link_libraries(${name} PUBLIC raylib Threads::Threads ${CMAKE_DL_LIBS})   # jobs.c, thread.c, script_runtime.c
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

# Windows laptops with two GPUs: executables export the symbols the NVIDIA and AMD drivers read
# to run them on the dedicated GPU. The source is compiled into each program that links the
# engine (a DLL's exports would not count). Linux asks at run time instead (rl_gpu.c).
option(EB_DEDICATED_GPU "Windows: ask for the dedicated GPU on laptops with two" ON)

engine_target(engine STATIC)
engine_target(engine_shared SHARED)
if(WIN32 AND EB_DEDICATED_GPU)
    foreach(t engine engine_shared)
        target_sources(${t} INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/platform/gpu_exports.c)
    endforeach()
endif()
set_target_properties(engine_shared PROPERTIES OUTPUT_NAME ebengine WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_compile_definitions(engine_shared PRIVATE EB_EXPORT_DATA INTERFACE EB_IMPORT_DATA)   # its data (reflect.h: EB_DATA)
# MinGW exports only the dllexport symbols once any exist (cJSON marks its own), so ask for all
if (WIN32 AND NOT MSVC)
    target_link_options(engine_shared PRIVATE -Wl,--export-all-symbols)
endif()
# A game module linked against it must not use anything that is not there: raylib.h declares
# functions eb_platform does not have yet, and the module should fail to build, not to load.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(engine_shared INTERFACE -Wl,--no-undefined)
endif()

# The script languages that are libraries of their own (languages/README.md)
# A project that builds the engine with its own game does not need them: the editor has them, and
# Export takes them from there.
if (CMAKE_CURRENT_SOURCE_DIR STREQUAL "${CMAKE_SOURCE_DIR}/engine")
    set(own ON)
else()
    set(own OFF)
endif()
option(EB_SCRIPT_LANGUAGES "Build the runtimes of the script languages other than Lua" ${own})
if (EB_SCRIPT_LANGUAGES)
    add_subdirectory(languages/js)
    add_subdirectory(languages/py)
    add_subdirectory(languages/cpp)
    add_subdirectory(languages/rust)
endif()
