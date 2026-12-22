# ebscript_js: JavaScript (QuickJS-ng), a library of its own that Export ships only with games that
# have .js files. It does not link to the engine: see ScriptHost in engine/script_language.h.
set(QUICKJS ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs/src)
set(GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
embed_file(${CMAKE_CURRENT_SOURCE_DIR}/prelude.js ${GENERATED}/prelude_js.h prelude_js)

add_library(quickjs OBJECT ${QUICKJS}/quickjs.c ${QUICKJS}/libregexp.c ${QUICKJS}/libunicode.c ${QUICKJS}/dtoa.c)
target_include_directories(quickjs PUBLIC ${QUICKJS})
target_compile_definitions(quickjs PRIVATE _GNU_SOURCE)
set_target_properties(quickjs PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if (WIN32)
    target_compile_definitions(quickjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
endif()
# Upstream code: its warnings are not ours to fix. The options also go to the files that include
# quickjs.h.
if (MSVC)
    target_compile_options(quickjs PRIVATE /w /experimental:c11atomics)
else()
    target_compile_options(quickjs PRIVATE -w -fno-strict-aliasing -ffunction-sections -fdata-sections)
endif()

add_library(ebscript_js MODULE js.c js_values.c js_views.c $<TARGET_OBJECTS:quickjs>)
add_dependencies(ebscript_js engine_script_bindings)
target_include_directories(ebscript_js PRIVATE ${QUICKJS} ${GENERATED} ${CMAKE_CURRENT_SOURCE_DIR}/../../include
                           $<TARGET_PROPERTY:raylib,INTERFACE_INCLUDE_DIRECTORIES> ${CMAKE_CURRENT_BINARY_DIR}/../../generated)
set_target_properties(ebscript_js PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/runtimes)
foreach (config ${CMAKE_CONFIGURATION_TYPES})                 # Visual Studio: no Debug folder in between
    string(TOUPPER ${config} config)
    set_target_properties(ebscript_js PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${config} ${CMAKE_BINARY_DIR}/runtimes)
endforeach()
if (MSVC)
    target_compile_options(ebscript_js PRIVATE /W4)
else()
    target_compile_options(ebscript_js PRIVATE -Wall -Wextra)
    target_link_options(ebscript_js PRIVATE -Wl,--gc-sections)
    if (WIN32)
        target_link_options(ebscript_js PRIVATE -static-libgcc -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic)
    else()
        target_link_options(ebscript_js PRIVATE -Wl,--no-undefined)
        target_link_libraries(ebscript_js PRIVATE m Threads::Threads)
    endif()
endif()

# What must go wherever the library goes
configure_file(${QUICKJS}/../LICENSE ${CMAKE_BINARY_DIR}/runtimes/ebscript_js-license.txt COPYONLY)
add_custom_command(TARGET ebscript_js POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_BINARY_DIR}/../../generated/endbullet.d.ts ${CMAKE_BINARY_DIR}/runtimes/endbullet.d.ts VERBATIM)
