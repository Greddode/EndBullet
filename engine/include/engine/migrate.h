#ifndef ENGINE_MIGRATE_H
#define ENGINE_MIGRATE_H
#include <stdbool.h>
#include "engine/project.h"

// Project file formats, and upgrading files written by an older engine.
//
// Each file the engine writes into a project carries a format number: "format" at the top
// of the JSON. It goes up by one whenever the file's layout changes in a way an older
// reader would get wrong, and each new number comes with a step that upgrades a file from
// the number before it. A file with no "format" is format 0 (from before the numbers).
//
//   kind      files                         format now
//   project   project.json                  PROJECT_FORMAT  (project.h)
//   scene     *.scene, *.prefab             SCENE_FORMAT    (scene.h)
//   terrain   *.terrain                     TERRAIN_FORMAT  (terrain.h); the old binary
//                                           section files count as format 1
//
// Older files still load: Project_Open and Scene_FromJSON upgrade them in memory (the
// terrain loader reads the binary files itself). Migrate_Project upgrades the files on disk,
// copying each one into a backup folder first. Files made by a newer engine are never
// changed; loading them logs a warning.
//
// Adding a format: bump the number, write a step from the old number (migrate.c's step
// lists) and add a fixture file of the old format to engine/tests/fixtures/migrate.

struct cJSON;

typedef enum { MIGRATE_PROJECT, MIGRATE_SCENE, MIGRATE_TERRAIN, MIGRATE_KINDS } MigrateKind;

typedef enum {
    MIGRATE_CURRENT,       // already the format this engine writes
    MIGRATE_OLDER,         // an older format (Migrate_JSON: it was upgraded)
    MIGRATE_NEWER,         // made by a newer engine: left as it is
    MIGRATE_FAILED,        // unreadable, or a step failed
} MigrateStatus;

int         Migrate_Current(MigrateKind kind);       // the format this engine writes
const char *Migrate_KindName(MigrateKind kind);      // "project", "scene", "terrain"
// The kind a project file has by its name, or -1 for files that have no format.
int         Migrate_KindOf(const char *path);
int         Migrate_FormatOf(const struct cJSON *doc);   // its "format"; 0 when missing

// One upgrade: from format 'from' to from + 1. 'what' says what it changes (it is logged).
typedef struct {
    int         from;
    const char *what;
    bool      (*run)(struct cJSON *doc);
} MigrateStep;

// Upgrades doc in place, one step at a time, to 'target', setting "format" after each step.
// False if a step is missing or fails (doc may be partly upgraded then).
bool          Migrate_RunSteps(struct cJSON *doc, const MigrateStep *steps, int count, int target);
// Upgrades a JSON document of this kind to the current format in memory. Not for terrain
// (its old files are not JSON): that gives MIGRATE_FAILED.
MigrateStatus Migrate_JSON(MigrateKind kind, struct cJSON *doc);

// A file on disk. Check reads its format (to *format, may be NULL) and says how it compares.
MigrateStatus Migrate_CheckFile(const char *path, MigrateKind kind, int *format);
// Copies the file to backup_path (making its folders), then upgrades the file in place.
// A terrain also gets its two data files next to it (terrain.h); any already there are
// backed up too. False (and the file untouched) if the backup or the upgrade fails.
bool          Migrate_File(const char *path, MigrateKind kind, const char *backup_path);

// A whole project: project.json and every scene, prefab and terrain under the project
// folder, skipping folders whose names start with '.' and the build and export folders.
#define MIGRATE_BACKUP_FOLDER ".migrate-backup"
#define MIGRATE_LIST_MAX      16

typedef struct {
    int  checked, older, newer, failed, upgraded;
    char older_files[MIGRATE_LIST_MAX][PROJECT_PATH_MAX];   // relative paths, the first few
    char newer_files[MIGRATE_LIST_MAX][PROJECT_PATH_MAX];
    char backup[PROJECT_PATH_MAX + 64]; // where the originals went; "" when nothing was upgraded
} MigrateReport;

// Looks at every file and fills the report (changes nothing).
void Migrate_Scan(const Project *project, MigrateReport *r);
// Upgrades every older file, each backed up first under
// <project>/.migrate-backup/<date>-<time>/<its relative path>. Logs each file.
// True if every older file was upgraded.
bool Migrate_Project(const Project *project, MigrateReport *r);

#endif
