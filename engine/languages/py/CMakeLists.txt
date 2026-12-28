# ebscript_py: Python (pocketpy), a library of its own that Export ships only with games that have .py
# files. It does not link to the engine: see ScriptHost in engine/script_language.h.
set(POCKETPY ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/pocketpy)
set(GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/prelude.py ${GENERATED}/prelude_py.h prelude_py)

file(GLOB_RECURSE POCKETPY_SOURCES CONFIGURE_DEPENDS ${POCKETPY}/src/*.c)
add_library(pocketpy OBJECT ${POCKETPY_SOURCES})
target_include_directories(pocketpy PUBLIC ${POCKETPY}/include)
# No files, processes, sockets or threads for scripts. NDEBUG always: its checks end the program.
set(POCKETPY_OPTIONS PK_ENABLE_OS=0 PK_ENABLE_THREADS=0 PK_ENABLE_DLL=0 PK_ENABLE_DETERMINISM=0 PK_ENABLE_WATCHDOG=0 PK_MAX_MODULE_PATH_LEN=255)
target_compile_definitions(pocketpy PRIVATE ${POCKETPY_OPTIONS} NDEBUG)
set_target_properties(pocketpy PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
# Upstream code: its warnings are not ours to fix
if (MSVC)
    target_compile_definitions(pocketpy PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(pocketpy PRIVATE /w /utf-8)
else()
    target_compile_options(pocketpy PRIVATE -w -fno-strict-aliasing -ffunction-sections -fdata-sections)
endif()

add_library(ebscript_py MODULE py.c py_modules.c py_values.c py_vectors.c py_views.c py_state.c $<TARGET_OBJECTS:pocketpy>)
add_dependencies(ebscript_py engine_script_bindings)
target_include_directories(ebscript_py SYSTEM PRIVATE ${POCKETPY}/include)
target_include_directories(ebscript_py PRIVATE ${GENERATED} ${CMAKE_CURRENT_SOURCE_DIR}/../../include
                           $<TARGET_PROPERTY:raylib,INTERFACE_INCLUDE_DIRECTORIES> ${CMAKE_CURRENT_BINARY_DIR}/../../generated)
target_compile_definitions(ebscript_py PRIVATE ${POCKETPY_OPTIONS} NDEBUG)       # (it sees pocketpy's insides, so they must be the same)
set_target_properties(ebscript_py PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/runtimes)
foreach (config ${CMAKE_CONFIGURATION_TYPES})                 # Visual Studio: no Debug folder in between
    string(TOUPPER ${config} config)
    set_target_properties(ebscript_py PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${config} ${CMAKE_BINARY_DIR}/runtimes)
endforeach()
if (MSVC)
    target_compile_options(ebscript_py PRIVATE /W4)
else()
    target_compile_options(ebscript_py PRIVATE -Wall -Wextra -fno-strict-aliasing)
    target_link_options(ebscript_py PRIVATE -Wl,--gc-sections)
    if (WIN32)
        target_link_options(ebscript_py PRIVATE -static-libgcc)
    else()
        target_link_options(ebscript_py PRIVATE -Wl,--no-undefined)
        target_link_libraries(ebscript_py PRIVATE m)
    endif()
endif()

# What must go wherever the library goes
configure_file(${POCKETPY}/LICENSE ${CMAKE_BINARY_DIR}/runtimes/ebscript_py-license.txt COPYONLY)
add_custom_command(TARGET ebscript_py POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_BINARY_DIR}/../../generated/endbullet.pyi ${CMAKE_BINARY_DIR}/runtimes/endbullet.pyi VERBATIM)
