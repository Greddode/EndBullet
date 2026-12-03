#ifndef EDITOR_PROJECT_TEMPLATE_H
#define EDITOR_PROJECT_TEMPLATE_H
#include <stdbool.h>
#include "engine/project.h"

// Starter code for a new project (from editor/templates in the engine's source folder): a
// CMake build that uses this engine, and a game (game/game.c) that flies the scene's main
// camera, built both as a program and as the module Play mode loads. Also sets the
// project's game_module, game_build, game_source, game_program and main_scene. Files that
// already exist are left alone.
bool ProjectTemplate_Write(Project *p);

#endif
