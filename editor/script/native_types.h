#ifndef EDITOR_NATIVE_TYPES_H
#define EDITOR_NATIVE_TYPES_H
#include <stddef.h>

// The components as structs, for scripts in C++ and Rust, which use an entity's component in place. Written from the
// components' reflection before a build, the project's own among them.

// endbullet_components.hpp. api: endbullet_api.hpp, so that no name is there twice. Free with free().
char *NativeTypes_Cpp(const char *api);
// endbullet_components.rs, the same for Rust. api: endbullet_api.rs
char *NativeTypes_Rust(const char *api);
// Any text as a name in Rust. size: over 2
void  NativeTypes_RustName(const char *name, char *to, size_t size);

#endif
