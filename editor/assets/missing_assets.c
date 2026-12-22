// Missing assets in the edited scene (editor.h): logged when a scene opens, and kept as a
// list of entities, checked again every few seconds, for the Scene panel to mark.
#include "app/editor.h"
#include "engine/log.h"
#include <string.h>

#define MAX_MISSING 512
#define MAX_LOGGED  20

static Entity missing[MAX_MISSING];
static int    missing_n;
static double next_check;
static int    logged;

static void note(Entity entity, const char *field, const char *value, const char *problem, void *user) {
    bool report = *(bool *)user;
    if (missing_n < MAX_MISSING && (!missing_n || missing[missing_n - 1] != entity)) missing[missing_n++] = entity;
    if (report && logged++ < MAX_LOGGED)
        Log_Warning("Missing asset: '%s' %s = %s: %s", Scene_Name(ed.world, entity), field, value, problem);
}

static int check(bool report) {
    missing_n = 0;
    logged = 0;
    next_check = GetTime() + 2.0;
    if (!ed.world || !ed.has_project) return 0;
    int n = Scene_MissingAssets(ed.world, ed.project.root, note, &report);
    if (report && n > MAX_LOGGED) Log_Warning("Missing assets: %d more not listed", n - MAX_LOGGED);
    if (report && n) Log_Warning("The scene uses %d missing asset%s: they draw as magenta checker cubes, and the Inspector and Scene panel mark them", n, n == 1 ? "" : "s");
    return n;
}

int MissingAssets_Report(void) { return check(true); }

bool MissingAssets_Has(Entity entity) {
    if (GetTime() >= next_check) check(false);
    for (int i = 0; i < missing_n; i++) if (missing[i] == entity) return true;
    return false;
}
