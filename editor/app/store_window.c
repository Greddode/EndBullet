#include "app/store_window.h"
#include "engine/pluginstore.h"
#include "engine/script_language.h"
#include "engine/log.h"
#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

bool PluginStoreWindow_Open(const char *select_id) {
    char self[1024] = "";
#ifdef _WIN32
    snprintf(self, sizeof self, "%sebeditor.exe", GetApplicationDirectory());     // (windows.h clashes with raylib)
    char id[64];
    snprintf(id, sizeof id, "%s", select_id ? select_id : "");
    if (strpbrk(id, "\"&|<> ^%")) id[0] = 0;
    char quoted[1100];
    snprintf(quoted, sizeof quoted, "\"%s\"", self);
    const char *args[] = { quoted, "--store", id[0] ? id : "-", NULL };
    return _spawnv(_P_NOWAIT, self, args) != -1;
#else
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) { Log_Error("Plugin store: cannot find the editor program"); return false; }
    self[n] = 0;
    if (strchr(self, '\'') || (select_id && strpbrk(select_id, "'\"\\$` &;|<>"))) return false;
    char cmd[1300];
    snprintf(cmd, sizeof cmd, "'%s' --store '%s' >/dev/null 2>&1 &", self, select_id && select_id[0] ? select_id : "-");
    return system(cmd) == 0;
#endif
}

void PluginStoreWindow_Poll(void) {
    static int seen = -1;
    static double next;
    if (GetTime() < next) return;
    next = GetTime() + 1.0;
    int now = PluginStore_Changes();
    if (seen >= 0 && now != seen) {
        Script_RuntimeRescan();
        Log_Info("Plugin store: the installed plugins changed");
    }
    seen = now;
}
