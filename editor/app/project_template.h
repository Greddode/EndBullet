#ifndef EDITOR_PROJECT_TEMPLATE_H
#define EDITOR_PROJECT_TEMPLATE_H
#include <stdbool.h>
#include "engine/project.h"

// "game_module" and "game_program" are this for a project with no C code of its own: Play
// runs the editor's built-in game (ebgame, next to the editor), and Export ships its player
// (player/ebplayer). The built-in game is the template game.c, so it behaves the same.
#define PROJECT_BUILTIN_GAME "builtin"

// PROJECT TEMPLATES are what "New project" offers: a folder in "templates/projects" (next to
// the editor, or editor/templates/projects in the engine's source), one per template:
//
//     third_person/template.cfg      name = Third Person
//                                    description = what it is, in a sentence or two
//                                    order = 1              (the picker's order; then by name)
//                                    terrain = terrain/main.terrain   (optional: a flat one is made there)
//     third_person/thumbnail.png     optional, shown in the picker (about 16:9)
//     third_person/files/...         copied into the new project, folders and all
//
// In text files (.lua, .scene, .md ...) @NAME@ becomes the project's name. A file the
// project already has is never overwritten. Adding a template is adding a folder.
#define PROJECT_TEMPLATE_DEFAULT "blank"

typedef struct {
    char id[48];               // the folder's name
    char name[48];
    char description[512];
    char thumbnail[1024];      // a path to the picture, "" if the template has none
    char terrain[128];         // a flat terrain file to make ("terrain/main.terrain"), "" for none
    int  order;
} ProjectTemplateInfo;

// The templates found, in picker order. Looked for again by Rescan (and the first time).
int  ProjectTemplate_Count(void);
const ProjectTemplateInfo *ProjectTemplate_Get(int index);
int  ProjectTemplate_Find(const char *id);           // its index, or -1
void ProjectTemplate_Rescan(void);

// Starter files for a new project from the template with this id (an unknown one: the
// default, with a warning in the log). Also adds .gitignore, and sets the project's
// game_module, game_program and main_scene.
//
// Without c_code the project runs on the built-in game, with Lua scripts only.
// With c_code, starter code too (from "templates"): a CMake build that uses this engine, and
// a game (game/game.c) that walks the scene's character or flies its main camera, built both
// as a program and as the module Play mode loads. Also sets game_build and game_source.
bool ProjectTemplate_Write(Project *project, const char *template_id, bool c_code);

// True when the engine's source folder is there, so a project with C code can build.
bool ProjectTemplate_CanWriteCode(void);
// The engine's source is a download of its own (the release's engine-source file), not part of the program folder. Where this
// version's copy goes, and what to tell a person who has none: the steps, for the log and the window.
const char *ProjectTemplate_SourceDownloadFolder(void);
const char *ProjectTemplate_SourceHelp(void);

#endif
