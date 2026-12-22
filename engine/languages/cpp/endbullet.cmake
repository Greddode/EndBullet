# Builds a project's C++ scripts into the one library the engine loads. The editor's native/CMakeLists.txt
# includes this and calls endbullet_scripts(); it passes
#   EB_PROJECT   the project's folder
#   EB_GENERATED the folder with endbullet_components.hpp, which the editor writes before each build
set(EB_CPP ${CMAKE_CURRENT_LIST_DIR})

function(endbullet_scripts)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)                     # for code editors
    file(GLOB_RECURSE scripts CONFIGURE_DEPENDS ${EB_PROJECT}/assets/*.cpp ${EB_PROJECT}/assets/*.cc ${EB_PROJECT}/assets/*.cxx)
    add_library(ebnative_cpp MODULE ${scripts} ${EB_CPP}/endbullet.cpp ${EB_CPP}/endbullet_api.cpp)
    set_source_files_properties(${EB_CPP}/endbullet.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS "EB_PROJECT_FOLDER=\"${EB_PROJECT}\"")
    target_compile_features(ebnative_cpp PRIVATE cxx_std_20)
    target_include_directories(ebnative_cpp PRIVATE ${EB_CPP} ${EB_GENERATED} ${EB_PROJECT}/assets)
    set_target_properties(ebnative_cpp PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
                          LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/new RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/new)
    foreach (config ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER ${config} config)
        set_target_properties(ebnative_cpp PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${config} ${CMAKE_BINARY_DIR}/new RUNTIME_OUTPUT_DIRECTORY_${config} ${CMAKE_BINARY_DIR}/new)
    endforeach()
    # The same header in every script: compiled once
    target_precompile_headers(ebnative_cpp PRIVATE ${EB_CPP}/endbullet.hpp)
    if (MSVC)
        target_compile_options(ebnative_cpp PRIVATE /W3 /utf-8 /EHsc)
        set_property(TARGET ebnative_cpp PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)          # nothing to install beside it
    else()
        target_compile_options(ebnative_cpp PRIVATE -Wall -Wextra -Wno-unused-parameter)
        if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(ebnative_cpp PRIVATE -fno-gnu-unique)          # such symbols would keep an old library in use
        endif()
        if (WIN32)
            target_link_options(ebnative_cpp PRIVATE -static)                    # nothing to ship beside it
        else()
            target_link_options(ebnative_cpp PRIVATE -static-libgcc -static-libstdc++)
        endif()
    endif()
    # In place only when it is whole: a running game loads it as soon as it is there
    set(library ebnative_cpp${CMAKE_SHARED_LIBRARY_SUFFIX})
    if (CMAKE_STRIP AND NOT MSVC)                             # for Export: without what a debugger needs
        file(MAKE_DIRECTORY ${EB_PROJECT}/build/native/ship)
        add_custom_command(TARGET ebnative_cpp POST_BUILD
            COMMAND ${CMAKE_STRIP} -o ${EB_PROJECT}/build/native/ship/${library} $<TARGET_FILE:ebnative_cpp> VERBATIM)
    endif()
    add_custom_command(TARGET ebnative_cpp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:ebnative_cpp> ${EB_PROJECT}/build/native/${library}.new
        COMMAND ${CMAKE_COMMAND} -E rename ${EB_PROJECT}/build/native/${library}.new ${EB_PROJECT}/build/native/${library}
        VERBATIM)
endfunction()
