# Turns a binary file into a C header (an unsigned char array), at configure time.
#   embed_file(<input> <output.h> <name>)  ->  static const unsigned char <name>[]; <name>_size
function(embed_file input output name)
    file(READ ${input} hex HEX)
    string(LENGTH "${hex}" len)
    math(EXPR size "${len} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
    file(WRITE ${output} "// Generated from ${input} by engine/fonts/embed.cmake\nstatic const unsigned char ${name}[] = {\n${bytes}\n};\nstatic const unsigned int ${name}_size = ${size};\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${input})
endfunction()
