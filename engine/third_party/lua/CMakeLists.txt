# Lua, compiled once and put into both engine libraries (static and shared).
file(GLOB LUA_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
add_library(lua_core OBJECT ${LUA_SOURCES})
set_target_properties(lua_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(lua_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if (UNIX)
    target_compile_definitions(lua_core PRIVATE LUA_USE_POSIX)   # no dlopen: the engine loads no C modules
endif()
# Upstream code: its warnings are not ours to fix
if (MSVC)
    target_compile_options(lua_core PRIVATE /w)
else()
    target_compile_options(lua_core PRIVATE -w)
endif()
