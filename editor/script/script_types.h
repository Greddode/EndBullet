#ifndef EDITOR_SCRIPT_TYPES_H
#define EDITOR_SCRIPT_TYPES_H
#include <stdbool.h>

// Types for code editors, in projects with JavaScript files: endbullet.d.ts in the project's folder
// describes everything scripts can call (from the runtimes folder) and every component the game
// has, and jsconfig.json makes editors such as VS Code read it. A jsconfig.json or tsconfig.json
// that is there already is left alone.

// Writes them if they are missing or out of date. Cheap when there is nothing to do.
void ScriptTypes_Update(const char *project_root);
// The components' types, from their reflection. Free with free().
char *ScriptTypes_Components(void);

#endif
