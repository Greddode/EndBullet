// The official plugins and the per-project switch (engine/plugin.h).
#include "engine/plugin.h"
#include "cJSON.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "raylib.h"

static const PluginInfo plugins[] = {
    { "strategy", "Strategy tools", "Selection, orders, building placement, the overhead camera, fog of war and the minimap, for overhead games",
      "", "Strategy Selection Orders Placement Selectable OverheadCamera Vision MapIcon Fog Minimap GameSpeed" },
    { "tile-grid", "Tile grid", "Tile-based levels made of entities, with generated rooms and corridors",
      "", "Grid Pieces GridCell .piece" },
    { "inventory", "Inventory, dialogue and shop", "The rules for an inventory, a conversation and a store, with ready-made screens for them",
      "", "Inventory Dialogue Shop Widgets" },
};

int Plugin_Count(void) { return (int)(sizeof plugins / sizeof *plugins); }
const PluginInfo *Plugin_At(int i) { return i >= 0 && i < Plugin_Count() ? &plugins[i] : NULL; }
const PluginInfo *Plugin_Find(const char *id) {
    for (int i = 0; id && i < Plugin_Count(); i++) if (strcmp(plugins[i].id, id) == 0) return &plugins[i];
    return NULL;
}

static cJSON *list_of(const Project *p) { return p && p->doc ? cJSON_GetObjectItemCaseSensitive((cJSON *)p->doc, "plugins") : NULL; }
bool Plugin_Listed(const Project *p) { return cJSON_IsArray(list_of(p)); }

static bool listed_has(const Project *p, const char *id) {
    cJSON *a = list_of(p);
    for (cJSON *v = a ? a->child : NULL; v; v = v->next) if (cJSON_IsString(v) && strcmp(v->valuestring, id) == 0) return true;
    return false;
}

static bool needs_has(const char *needs, const char *id) {
    size_t n = strlen(id);
    for (const char *s = needs; *s; ) {
        while (*s == ' ') s++;
        const char *e = s;
        while (*e && *e != ' ') e++;
        if ((size_t)(e - s) == n && strncmp(s, id, n) == 0) return true;
        s = e;
    }
    return false;
}

bool Plugin_Enabled(const Project *p, const char *id) {
    if (!Plugin_Find(id)) return false;
    if (!Plugin_Listed(p)) return true;
    if (listed_has(p, id)) return true;
    for (int i = 0; i < Plugin_Count(); i++)             // one that is on and needs this one
        if (needs_has(plugins[i].needs, id) && listed_has(p, plugins[i].id)) return true;
    return false;
}

void Plugin_Set(Project *p, const char *id, bool on) {
    if (!p || !Plugin_Find(id)) return;
    if (!p->doc) p->doc = cJSON_CreateObject();
    cJSON *doc = p->doc;
    if (!Plugin_Listed(p)) {                             // make the list explicit: what is on now
        cJSON *a = cJSON_CreateArray();
        for (int i = 0; i < Plugin_Count(); i++) cJSON_AddItemToArray(a, cJSON_CreateString(plugins[i].id));
        if (cJSON_GetObjectItemCaseSensitive(doc, "plugins")) cJSON_ReplaceItemInObjectCaseSensitive(doc, "plugins", a);
        else cJSON_AddItemToObject(doc, "plugins", a);
    }
    cJSON *a = list_of(p);
    if (on && !listed_has(p, id)) cJSON_AddItemToArray(a, cJSON_CreateString(id));
    if (!on) for (int i = 0, n = cJSON_GetArraySize(a); i < n; i++) {
        cJSON *v = cJSON_GetArrayItem(a, i);
        if (cJSON_IsString(v) && strcmp(v->valuestring, id) == 0) { cJSON_DeleteItemFromArray(a, i); break; }
    }
    if (on) for (int i = 0; i < Plugin_Count(); i++)     // what it needs comes along
        if (needs_has(plugins[(int)(Plugin_Find(id) - plugins)].needs, plugins[i].id)) Plugin_Set(p, plugins[i].id, true);
}

// ---------- Which plugins a project uses ----------

static bool has_word(const char *text, const char *word) {
    size_t n = strlen(word);
    for (const char *s = text; (s = strstr(s, word)); s += n) {
        bool lead = s == text || !(((s[-1] | 32) >= 'a' && (s[-1] | 32) <= 'z') || (s[-1] >= '0' && s[-1] <= '9') || s[-1] == '_');
        char c = s[n];
        bool trail = !(((c | 32) >= 'a' && (c | 32) <= 'z') || (c >= '0' && c <= '9') || c == '_') || word[0] == '.';
        if (lead && trail) return true;
    }
    return false;
}

static bool text_file(const char *name) {
    static const char *ext[] = { ".lua", ".scene", ".json", ".prefab", ".js", ".py", ".graph", ".vcode", ".ui", ".piece", ".timeline", ".cpp", ".c", ".h", ".rs" };
    size_t n = strlen(name);
    for (size_t i = 0; i < sizeof ext / sizeof *ext; i++) { size_t e = strlen(ext[i]); if (n >= e && strcmp(name + n - e, ext[i]) == 0) return true; }
    return false;
}

static void scan(const char *dir, bool used[], int depth) {
    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count; i++) {
        const char *path = list.paths[i];
        if (DirectoryExists(path)) { if (depth < 12 && !strstr(path, "/.") && !strstr(path, "/export")) scan(path, used, depth + 1); continue; }
        if (!text_file(path)) continue;
        for (int k = 0; k < Plugin_Count(); k++) {
            if (used[k]) continue;
            if (strstr(plugins[k].markers, ".piece") && strstr(path, ".piece")) { used[k] = true; continue; }
            if (GetFileLength(path) > 4 * 1024 * 1024) continue;
            char *text = LoadFileText(path);
            if (!text) continue;
            char buf[512];
            for (const char *m = plugins[k].markers; *m && !used[k]; ) {
                while (*m == ' ') m++;
                int n = 0;
                while (*m && *m != ' ' && n < (int)sizeof buf - 1) buf[n++] = *m++;
                buf[n] = 0;
                if (n && buf[0] != '.' && has_word(text, buf)) used[k] = true;
            }
            UnloadFileText(text);
        }
    }
    UnloadDirectoryFiles(list);
}

int Plugin_Detect(const Project *p, const char **out, int max) {
    bool used[16] = { false };
    if (!p) return 0;
    scan(p->root, used, 0);
    for (int pass = 0; pass < 3; pass++)                 // what the used ones need
        for (int i = 0; i < Plugin_Count(); i++)
            if (used[i]) for (int k = 0; k < Plugin_Count(); k++) if (needs_has(plugins[i].needs, plugins[k].id)) used[k] = true;
    int n = 0;
    for (int i = 0; i < Plugin_Count() && n < max; i++) if (used[i]) out[n++] = plugins[i].id;
    return n;
}
