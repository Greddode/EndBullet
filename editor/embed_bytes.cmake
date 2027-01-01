# Run at build time: cmake -DINPUT=<file> -DOUTPUT=<header.h> -DNAME=<c name> -P embed_bytes.cmake
# Like engine/fonts/embed.cmake, for a file that the build makes (so it cannot be read when CMake configures).
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" len)
math(EXPR size "${len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
string(REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
set(text "// Generated from ${INPUT} by editor/embed_bytes.cmake\nstatic const unsigned char ${NAME}[] = {\n${bytes}\n0};\nstatic const unsigned int ${NAME}_size = ${size};\n")
set(old "")
if(EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" old)
endif()
if(NOT old STREQUAL text)          # left alone when it is the same, so that nothing is built again
    file(WRITE "${OUTPUT}" "${text}")
endif()
