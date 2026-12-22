#include "app/editor.h"
#include "app/autosave.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

// The editor's autosave (autosave.h): a copy of the unsaved scene, terrain and project
// settings, written a while after a change, deleted on Save. One found when a project
// opens is offered back (Recover or Discard).
//
// While playing, ed.world is the scene the game changes, thrown away on Stop: the copy is
// of the scene as it was when Play started (Play_EditedWorld), which Stop puts back.

static AutosaveClock clock_;
static int  interval = 120;          // seconds (editor.cfg: autosave_seconds; 0 = off)
static bool offered;                 // a copy from an earlier run waits for an answer
static AutosaveInfo found;

static const char *folder(void) { return Project_Path(&ed.project, AUTOSAVE_FOLDER); }

void AutosaveEdit_SetInterval(int seconds) {
    interval = seconds;
    clock_.interval = seconds;
}

void AutosaveEdit_ProjectOpened(void) {
    AutosaveClock_Init(&clock_, interval, ed.revision);
    offered = Autosave_Find(folder(), &found);
    if (offered) {
        char when[64];
        AutosaveEdit_Offered(when, sizeof when);
        Log_Warning("Unsaved changes from %s were found (the editor did not close properly)", when);
    }
}

void AutosaveEdit_ProjectClosed(void) { offered = false; }

static bool write_now(void) {
    AutosaveParts parts = { .world = Play_EditedWorld(),
                            .scene_rel = Project_GetString(&ed.project, "main_scene", DEFAULT_SCENE_PATH),
                            .terrain = ed.terrain, .terrain_rel = Editor_TerrainRel(),
                            .project = &ed.project };
    if (!parts.terrain_rel[0]) parts.terrain = NULL;
    if (!Autosave_Write(folder(), &parts, (long long)time(NULL))) {
        Log_Warning("Autosave: could not write %s", folder());
        return false;
    }
    AutosaveClock_Written(&clock_, ed.revision);
    return true;
}

void AutosaveEdit_Frame(void) {
    if (!ed.has_project || offered) return;          // never over a copy still on offer
    if (!AutosaveClock_Due(&clock_, GetTime(), Play_EditedDirty(), ed.revision)) return;
    // Not in the middle of a drag, a stroke or a typed value: soon after
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || Gizmo_Busy() || Editor_TextEditing()) return;
    if (!write_now()) AutosaveClock_Retry(&clock_, GetTime());
}

void AutosaveEdit_Now(void) {
    if (!ed.has_project || offered) return;
    if (!Play_EditedDirty()) { Log_Info("Autosave: nothing unsaved"); return; }
    if (write_now()) Log_Info("Autosaved to %s", folder());
}

void AutosaveEdit_Discard(void) {
    if (!ed.has_project) return;
    Autosave_Discard(folder());
    offered = false;
    AutosaveClock_Written(&clock_, ed.revision);
}

bool AutosaveEdit_Offered(char *when, size_t size) {
    if (!offered) return false;
    if (when && size) {
        time_t t = (time_t)found.time;
        struct tm *tm = localtime(&t);
        if (!tm || !strftime(when, size, "%Y-%m-%d %H:%M", tm)) snprintf(when, size, "an earlier session");
    }
    return true;
}

void AutosaveEdit_Recover(void) {
    if (!offered) return;
    offered = false;
    if (Play_IsPlaying()) Play_Toggle();
    if (found.project_folder[0]) {                   // its settings, in this project's folder
        Project project;
        if (Project_Open(&project, found.project_folder)) {
            snprintf(project.root, sizeof project.root, "%s", ed.project.root);
            Project_Close(&ed.project);
            ed.project = project;
        }
    }
    if (found.scene_file[0] && !SceneEdit_Load(found.scene_file))
        Log_Error("Autosave: could not read the scene in %s; the saved one is kept", found.scene_file);
    History_Clear();
    Editor_SyncTerrain();                            // the terrain the scene names, as saved
    if (found.terrain_file[0] && strcmp(found.terrain_rel, Editor_TerrainRel()) == 0) {
        Terrain *terrain = Terrain_Load(found.terrain_file);
        if (terrain) Editor_ReplaceTerrain(terrain);
        else Log_Error("Autosave: could not read the terrain in %s", found.terrain_file);
    }
    Editor_MarkDirty();
    Log_Warning("Recovered the unsaved changes: Save to keep them");
}
