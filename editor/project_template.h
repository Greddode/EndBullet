#ifndef EDITOR_PROJECT_TEMPLATE_H
#define EDITOR_PROJECT_TEMPLATE_H
#include <stdbool.h>
#include "engine/project.h"

// "game_module" and "game_program" are this for a project with no C code of its own: Play
// runs the editor's built-in game (ebgame, next to the editor), and Export ships its player
// (player/ebplayer). The built-in game is the template game.c, so it behaves the same.
#define PROJECT_BUILTIN_GAME "builtin"

// Starter files for a new project. With c_code, starter code (from the templates): a
// CMake build that uses this engine, and a game (game/game.c) that flies the scene's main
// camera, built both as a program and as the module Play mode loads. Also sets the
// project's game_module, game_build, game_source, game_program and main_scene. Files that
// already exist are left alone. Without c_code: a sample Lua script, and the project runs on
// the built-in game. The templates are in "templates" next to the editor, or in the engine's
// source folder.
bool ProjectTemplate_Write(Project *p, bool c_code);

// True when the engine's source folder is there, so a project with C code can build.
bool ProjectTemplate_CanWriteCode(void);

#endif
