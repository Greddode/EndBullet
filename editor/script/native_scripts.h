#ifndef EDITOR_NATIVE_SCRIPTS_H
#define EDITOR_NATIVE_SCRIPTS_H
#include <stdbool.h>
#include <stddef.h>

// Scripts in compiled languages (C++): the build that makes a project's .cpp files into the library the engine
// loads (engine/src/scripting/script_native.c), run in the background when a file is saved and before Play and
// Export. The project gets native/CMakeLists.txt, which is its own to change; the rest is made anew in
// build/native. Compile errors go to the log as "assets/spin.cpp:12:5: error: ...", and stay with their file.

typedef enum { NATIVE_NONE, NATIVE_CHANGED, NATIVE_BUILDING, NATIVE_READY, NATIVE_FAILED } NativeState;

// Call every frame. automatic: saved changes are built at once. root "": no project.
void NativeScripts_Frame(const char *root, bool automatic);
// NONE: the project has no such scripts. CHANGED: not built, or changed since
NativeState NativeScripts_State(void);
// Looks for changes now, and builds if there are any (or if again is set). False (reported) if it cannot start.
bool NativeScripts_Build(const char *root, bool again);
// Builds and waits for the end, for programs without a window. True if there is nothing to build, too.
bool NativeScripts_BuildNow(const char *root);
// The first compile error in a file of the project, NULL if there is none
const char *NativeScripts_FileError(const char *rel);
// Goes up with each build that ends
int  NativeScripts_Builds(void);
void NativeScripts_Stop(void);                               // the project or the editor is closing

// A line of a compiler or of CMake with the project's files as they are called in it, and the place written one way:
// "C:\game\assets\a.cpp(3,5): error C2065: x" is "assets/a.cpp:3:5: error C2065: x"
void NativeScripts_ShortLine(const char *root, const char *line, char *out, size_t size);

#endif
