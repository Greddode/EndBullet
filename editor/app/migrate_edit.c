#include "app/editor.h"
#include "engine/migrate.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

// Project file formats in the editor (migrate.h): a warning in the Log panel when a project
// opens with files of an older or a newer format, and File > Upgrade project files, which
// backs up and upgrades the older ones.

static void list(const char *what, char files[][PROJECT_PATH_MAX], int count) {
    char line[1024] = "";
    size_t n = 0;
    for (int i = 0; i < count && i < MIGRATE_LIST_MAX && n < sizeof line - 1; i++)
        n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", i ? ", " : "", files[i]);
    Log_Warning("  %s: %s%s", what, line, count > MIGRATE_LIST_MAX ? ", ..." : "");
}

void MigrateEdit_ProjectOpened(void) {
    MigrateReport r;
    Migrate_Scan(&ed.project, &r);
    if (r.older) {
        Log_Warning("%d project %s an older format. They still load; File > Upgrade project files"
                    " backs them up and upgrades them.", r.older, r.older == 1 ? "file uses" : "files use");
        list("older", r.older_files, r.older);
    }
    if (r.newer) {
        Log_Warning("%d project %s made by a newer engine; settings this engine does not know may"
                    " be lost if you save them here.", r.newer, r.newer == 1 ? "file was" : "files were");
        list("newer", r.newer_files, r.newer);
    }
    if (r.failed) Log_Warning("%d project %s not be read to check %s format", r.failed,
                              r.failed == 1 ? "file could" : "files could", r.failed == 1 ? "its" : "their");
}

bool MigrateEdit_Run(void) {
    MigrateReport r;
    bool ok = Migrate_Project(&ed.project, &r);
    if (!ok) Log_Error("Some project files could not be upgraded (see above)");
    return ok;
}
