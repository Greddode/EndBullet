#ifndef EDITOR_NATIVE_TYPES_H
#define EDITOR_NATIVE_TYPES_H

// The components as structs, for scripts in C++, which use an entity's component in place. Written from the
// components' reflection before a build, the project's own among them.

// endbullet_components.hpp. api: endbullet_api.hpp, so that no name is there twice. Free with free().
char *NativeTypes_Cpp(const char *api);

#endif
