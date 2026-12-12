# Turns a binary file into a C header (an unsigned char array), at configure time.
#   embed_file(<input> <output.h> <name>)  ->  static const unsigned char <name>[]; <name>_size
function(embed_file input output name)
    get_filename_component(input "${input}" ABSOLUTE)   # one spelling (no ".."), for the check below
    file(READ ${input} hex HEX)
    string(LENGTH "${hex}" len)
    math(EXPR size "${len} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
    file(WRITE ${output} "// Generated from ${input} by engine/fonts/embed.cmake\nstatic const unsigned char ${name}[] = {\n${bytes}\n};\nstatic const unsigned int ${name}_size = ${size};\n")
    # Re-run CMake when the input changes. Listed once for the whole build: Ninja on Windows
    # fails ("defined as an output multiple times") when two directories list the same file.
    get_property(seen GLOBAL PROPERTY EB_EMBED_DEPENDS)
    if(NOT input IN_LIST seen)
        set_property(GLOBAL APPEND PROPERTY EB_EMBED_DEPENDS ${input})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${input})
    endif()
endfunction()
