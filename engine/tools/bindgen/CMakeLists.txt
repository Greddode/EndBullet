# eb_bindgen: writes the Lua glue for EB_SCRIPT functions (engine/include/engine/script_bind.h).
# Runs on the build machine during the engine's build.
add_executable(eb_bindgen bindgen.c)
if (MSVC)
    target_compile_options(eb_bindgen PRIVATE /W4)
    target_compile_definitions(eb_bindgen PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(eb_bindgen PRIVATE -Wall -Wextra)
endif()
