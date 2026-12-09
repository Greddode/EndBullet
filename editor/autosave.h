#ifndef EDITOR_AUTOSAVE_H
#define EDITOR_AUTOSAVE_H
// Autosave: copies of unsaved work, kept apart from the project's own files, so a crash
// loses at most a few minutes. The editor writes one when there are unsaved changes and
// deletes it when the project is saved, or when its changes are thrown away on purpose;
// one still there when a project opens means the editor did not close properly.
//
// An autosave lives in a folder of its own (<project>/.editor/autosave):
//
//     autosave.json     which slot holds the latest copy, when it was made, and what of
//     0/  1/            the scene, the terrain and project.json, alternately in each slot
//
// A new copy goes into the slot the manifest does not name, and the manifest, replaced in
// one step, names it only once all of it is written: a crash while writing leaves the
// previous copy whole.
//
// AutosaveClock decides when to write: once the changes have waited `interval` seconds
// since the first one not yet in a copy (so steady editing does not put it off).
//
// This module knows nothing of the editor, so it can be tested on its own.
#include "engine/scene.h"
#include "engine/terrain.h"
#include "engine/project.h"
#include <stdbool.h>

#define AUTOSAVE_FOLDER ".editor/autosave"      // under the project's folder

typedef struct {
    double   interval;          // seconds; 0 or less: never due
    double   changed_at;        // when the first change not in a copy was seen
    unsigned written;           // the revision the last copy holds
    bool     pending;           // there is a change not in a copy
} AutosaveClock;

void AutosaveClock_Init(AutosaveClock *c, double interval, unsigned revision);
// revision: counts the editor's changes. dirty: there are unsaved changes at all (when
// there are none, nothing is due and the current revision counts as kept).
bool AutosaveClock_Due(AutosaveClock *c, double now, bool dirty, unsigned revision);
void AutosaveClock_Written(AutosaveClock *c, unsigned revision);
void AutosaveClock_Retry(AutosaveClock *c, double now);   // a write failed: wait another interval

// What a copy holds; any part may be left out (NULL)
typedef struct {
    const World   *world;       // the scene being edited
    const char    *scene_rel;   // where it belongs in the project
    const Terrain *terrain;
    const char    *terrain_rel;
    const Project *project;     // its project.json
} AutosaveParts;

typedef struct {
    long long time;                       // when it was written (seconds since 1970)
    int  slot;
    char scene_rel[PROJECT_PATH_MAX];     // "" if it holds no scene
    char terrain_rel[PROJECT_PATH_MAX];   // "" if it holds no terrain
    char scene_file[PROJECT_PATH_MAX + 64];     // the copies ("" when left out)
    char terrain_file[PROJECT_PATH_MAX + 64];
    char project_folder[PROJECT_PATH_MAX + 64]; // holds the copy of project.json
} AutosaveInfo;

// folder: the autosave folder (made if missing). time: stored as when it was written.
bool Autosave_Write(const char *folder, const AutosaveParts *parts, long long time);
bool Autosave_Find(const char *folder, AutosaveInfo *out);   // false if none (or it is damaged)
void Autosave_Discard(const char *folder);                   // deletes every copy

#endif
