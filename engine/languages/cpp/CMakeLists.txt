# What a project's C++ scripts are built with, gathered in runtimes/cpp: nothing of it is compiled here.
set(TO ${CMAKE_BINARY_DIR}/runtimes/cpp)
set(FILES ${CMAKE_CURRENT_SOURCE_DIR}/endbullet.hpp ${CMAKE_CURRENT_SOURCE_DIR}/endbullet.cpp ${CMAKE_CURRENT_SOURCE_DIR}/endbullet.cmake
          ${CMAKE_CURRENT_SOURCE_DIR}/../eb_native.h ${SCRIPT_API_CPP})
add_custom_command(OUTPUT ${TO}/copied.txt
    COMMAND ${CMAKE_COMMAND} -E make_directory ${TO}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FILES} ${TO}
    COMMAND ${CMAKE_COMMAND} -E touch ${TO}/copied.txt
    DEPENDS ${FILES} VERBATIM)
add_custom_target(ebnative_cpp_files ALL DEPENDS ${TO}/copied.txt)
add_dependencies(ebnative_cpp_files engine_script_bindings)
