# What a project's Rust scripts are built with, gathered in runtimes/rust: nothing of it is compiled here.
set(TO ${CMAKE_BINARY_DIR}/runtimes/rust)
file(GLOB FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.rs)
list(APPEND FILES ${SCRIPT_API_RUST})
add_custom_command(OUTPUT ${TO}/copied.txt
    COMMAND ${CMAKE_COMMAND} -E make_directory ${TO}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FILES} ${TO}
    COMMAND ${CMAKE_COMMAND} -E touch ${TO}/copied.txt
    DEPENDS ${FILES} VERBATIM)
add_custom_target(ebnative_rust_files ALL DEPENDS ${TO}/copied.txt)
add_dependencies(ebnative_rust_files engine_script_bindings)
