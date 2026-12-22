#ifndef EDITOR_SCRIPT_TYPES_H
#define EDITOR_SCRIPT_TYPES_H
#include <stdbool.h>

// Types for code editors, in projects with JavaScript or Python files: endbullet.d.ts in the project's folder
// describes everything scripts can call (from the runtimes folder) and every component the game
// has, and jsconfig.json makes editors such as VS Code read it. A jsconfig.json or tsconfig.json
// that is there already is left alone. Python files get endbullet.pyi, and __builtins__.pyi, which makes
// editors know the names without an import.

// Writes them if they are missing or out of date. Cheap when there is nothing to do.
void ScriptTypes_Update(const char *project_root, bool js, bool python);
// The components' types, from their reflection. Free with free().
char *ScriptTypes_Components(void);
// endbullet.pyi with them, from the one the runtime comes with. NULL if that is no such file.
char *ScriptTypes_Python(const char *api);

#endif
