#ifndef ENGINE_EXPORT_H
#define ENGINE_EXPORT_H
#include <stdbool.h>
#include <stdint.h>
#include "engine/project.h"

// Exporting a project: everything a player needs, in one folder.
//
//     <out_dir>/<program>            the game program, copied (made executable on Linux)
//     <out_dir>/<program>.pak        the game's data (pack.h)
//     <out_dir>/<program>.export.txt what went into the pack, file by file
//
//     <out_dir>/ebscript_js.so       the JavaScript runtime (.dll on Windows) and its license,
//                                    only if the game has .js files. Lua is in the program.
//
// (<program> is the program's file name without ".exe", or ExportOptions.program_name.) On Windows, any .dll files next
// to the program are copied too. The game finds its data by calling Pack_MountNextToProgram
// and then Project_Find(GetApplicationDirectory()) as it does in development.
//
// WHAT GOES IN THE PACK, under the same relative paths as in the project folder:
//   - project.json
//   - everything under scenes/, terrain/ and assets/ (assets are all taken, not only what
//     scenes name, because game code loads assets by name too)
//   - every model file a scene's Model component names, wherever it is in the project
//   - each file or folder listed in project.json's "export_include": ["data", "credits.txt"]
//   - every file a model asset reads (its glTF buffers and images: assets.h)
//   - asset_index.json, made by the export: each asset's GUID, path and type (assets.h)
// Left out: names starting with '.', *.tmp, *.bak and *~ files, and the assets' .meta files.
// Assets are imported first (new or changed ones only); failures are warnings.
//
// JSON files (project.json, *.scene, *.terrain, *.json) are stored in the binary form
// (bjson.h) when binary_json is on; the engine's loaders and VirtualFiles_LoadJSON read both. A file
// with one of those names that is not JSON (an old binary .terrain, say) is stored as is.
// Files that are already compressed (.png, .jpg, .ogg, .mp3, ...) are stored, others are
// compressed when that saves space.
//
// THE PROGRAM is project.json's "game_program" (relative to the project folder), or, when
// that is missing, "game_module" with a trailing "_game" taken off its name
// ("build/game/heroes_game" -> "build/game/heroes"). ".exe" is added on Windows when the name
// has no extension. Export_Project's game_exe argument, when not NULL, is used instead.
//
// The pack is written to "<name>.tmp" and renamed into place only when complete, and the
// program is copied the same way, so a failed export never leaves half-written files.

typedef struct {
    // Settings (ExportOptions_Default: all true)
    bool compress;           // DEFLATE files that shrink by it
    bool binary_json;        // JSON files in their binary form
    bool copy_program;       // false: write only the pack (and its list)
    char program_name[128];  // the name the program and pack get in out_dir, without ".exe"
                             // ("": the program's own name)

    // Results, filled in by Export_Project
    int      files;                          // files in the pack
    uint64_t bytes_in, bytes_stored;         // their sizes before and after compression
    int      warnings;                       // logged problems that did not stop the export
    char     pak_path[PROJECT_PATH_MAX];
    char     program_path[PROJECT_PATH_MAX]; // the copy in out_dir ("" if none)
    char     runtimes[128];                  // script languages whose runtime was added ("JavaScript")
    char     error[512];                     // why it failed ("" on success)
} ExportOptions;

ExportOptions ExportOptions_Default(void);

// The program to ship, as described above (an absolute path inside the project, or the
// project's setting as is). The answer is in a static buffer.
const char *Export_GameProgram(const Project *project);

// Exports the project into out_dir (made if needed). opt may be NULL (defaults). Logs what it
// does. False on failure, with the reason in opt->error and the log.
bool Export_Project(const Project *project, const char *out_dir, const char *game_exe, ExportOptions *opt);

#endif
