#ifndef ENGINE_PROJECT_H
#define ENGINE_PROJECT_H
#include <stdbool.h>

// A game project: a folder with a project.json at its top.
//
//     MyGame/
//       project.json     name, version, which terrain the game starts on
//       assets/          models, textures, sounds
//       scenes/          levels
//       terrain/         terrain files (engine/terrain.h)
//
// project.json is plain JSON, so it can be edited by hand and kept in git. Fields this
// version of the engine does not know are kept as they are when the project is saved.
// Its "format" is PROJECT_FORMAT; an older project.json is upgraded as it opens (migrate.h).
//
// The editor creates and opens projects. A game finds its own with Project_Find, which looks
// in a folder and then in each folder above it: next to the executable for a shipped game,
// or a few folders up for a development build in build/.

#define PROJECT_PATH_MAX 512
#define PROJECT_NAME_MAX 64
#define PROJECT_FILE     "project.json"
#define PROJECT_FORMAT   1

typedef struct {
    char root[PROJECT_PATH_MAX];               // the folder, no trailing slash
    char name[PROJECT_NAME_MAX];
    char version[32];                          // the game's own version ("0.1.0")
    char main_terrain[PROJECT_PATH_MAX];       // relative to root ("terrain/main.terrain"); "" = none
    void *doc;                                 // the whole JSON file (private)
} Project;

// Make the folder (and its parents), the standard subfolders and a new project.json.
// Fails if the folder already has a project.json.
bool        Project_Create(Project *project, const char *folder, const char *name);
bool        Project_Open(Project *project, const char *folder);        // false if no readable project.json
bool        Project_Find(Project *project, const char *start_folder);  // start_folder, then its parents (or the environment's EB_PROJECT)
bool        Project_Save(Project *project);                            // writes project.json
void        Project_Close(Project *project);

// Any other top-level text setting in project.json ("game_module", say). Get returns the
// fallback if it is missing or not text; Set adds or replaces it (written by Project_Save).
const char *Project_GetString(const Project *project, const char *key, const char *fallback);
// Whether the editor plays this project in a program of its own (its environment has EB_PLAY=1, with the
// project's folder in EB_PROJECT and maybe the scene to play in EB_SCENE): changed scripts are then taken up
// while it runs, and saves go to the project. Never in an exported game.
bool        Project_PlayedByEditor(void);
void        Project_SetString(Project *project, const char *key, const char *value);
// A file or folder moved (project-relative): each top-level text setting naming it, or a
// file under it, names the new place (in memory: Project_Save writes it). Returns how many.
int         Project_RetargetPaths(Project *project, const char *from, const char *to);

// root + "/" + relative. The answer lives in a small rotating buffer: copy it if you keep it.
const char *Project_Path(const Project *project, const char *relative);

#endif
