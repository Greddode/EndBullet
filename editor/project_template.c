#include "project_template.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef EB_SOURCE_DIR
#error "EB_SOURCE_DIR (the engine's source folder) is set by editor/CMakeLists.txt"
#endif

// "Hero's Quest 2" -> "heros_quest_2": a name for CMake targets and files.
static void slug_of(const char *name, char *out, size_t cap) {
    size_t k = 0;
    for (const char *s = name; *s && k + 1 < cap; s++) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[k++] = c;
        else if ((c == ' ' || c == '-' || c == '_') && k && out[k - 1] != '_') out[k++] = '_';
    }
    while (k && out[k - 1] == '_') k--;
    out[k] = '\0';
    static const char *taken[] = { "engine", "engine_shared", "raylib", "lua_core", "eb_bindgen", "game", "uninstall" };
    bool clash = !out[0] || (out[0] >= '0' && out[0] <= '9');
    for (size_t i = 0; i < sizeof taken / sizeof *taken; i++) clash |= strcmp(out, taken[i]) == 0;
    if (clash) {                                           // a CMake target of the engine's, or no name
        char copy[64];
        snprintf(copy, sizeof copy, "%s", out);
        snprintf(out, cap, "my_%.60s", copy[0] ? copy : "game");
    }
}

// The folder with the templates: "templates" next to the editor (an installed editor), else
// editor/templates in the engine's source folder.
static const char *template_dir(void) {
    static char dir[1024];
    snprintf(dir, sizeof dir, "%stemplates", GetApplicationDirectory());
    if (!DirectoryExists(dir)) snprintf(dir, sizeof dir, "%s/editor/templates", EB_SOURCE_DIR);
    return dir;
}

bool ProjectTemplate_CanWriteCode(void) {
    char top[1024];
    snprintf(top, sizeof top, "%s/CMakeLists.txt", EB_SOURCE_DIR);
    return FileExists(top);
}

// The template with @NAME@, @SLUG@ and @ENGINE@ filled in.
static char *fill(const char *text, const char *name, const char *slug) {
    const char *keys[] = { "@NAME@", "@SLUG@", "@ENGINE@" };
    const char *vals[] = { name, slug, EB_SOURCE_DIR };
    size_t cap = strlen(text) * 2 + 4096, n = 0;
    char *out = malloc(cap);
    if (!out) return NULL;
    for (const char *s = text; *s;) {
        int k = -1;
        for (int i = 0; i < 3; i++) if (strncmp(s, keys[i], strlen(keys[i])) == 0) k = i;
        const char *add = k >= 0 ? vals[k] : s;
        size_t len = k >= 0 ? strlen(vals[k]) : 1;
        if (n + len + 1 > cap) {
            char *bigger = realloc(out, cap = (n + len + 1) * 2);
            if (!bigger) { free(out); return NULL; }
            out = bigger;
        }
        memcpy(out + n, add, len);
        n += len;
        s += k >= 0 ? strlen(keys[k]) : 1;
    }
    out[n] = '\0';
    return out;
}

static bool write_one(const Project *p, const char *tmpl, const char *rel, const char *slug) {
    char dst[PROJECT_PATH_MAX * 2];
    snprintf(dst, sizeof dst, "%s", Project_Path(p, rel));
    if (FileExists(dst)) return true;                       // never overwrite the person's code
    char src[1024];
    int n = snprintf(src, sizeof src, "%s/%s", template_dir(), tmpl);
    if (n < 0 || (size_t)n >= sizeof src) { Log_Error("New project: the template path is too long"); return false; }
    char *text = LoadFileText(src);
    if (!text) { Log_Error("New project: the template %s is missing", src); return false; }
    char *out = fill(text, p->name, slug);
    UnloadFileText(text);
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(dst));
    bool ok = out && SaveFile_MakeFolder(dir) && SaveFileText(dst, out);
    free(out);
    if (!ok) Log_Error("New project: could not write %s", dst);
    return ok;
}

bool ProjectTemplate_Write(Project *p, bool c_code) {
    char slug[64];
    slug_of(p->name, slug, sizeof slug);
    if (!c_code) {
        bool ok = write_one(p, "gitignore.in", ".gitignore", slug)
               && write_one(p, "spin.lua.in", "assets/scripts/spin.lua", slug);
        Project_SetString(p, "game_module", PROJECT_BUILTIN_GAME);
        Project_SetString(p, "game_program", PROJECT_BUILTIN_GAME);
        Project_SetString(p, "main_scene", "scenes/main.scene");
        Log_Info("New project: it runs on the built-in game; add behaviour with Lua scripts");
        return Project_Save(p) && ok;
    }
    bool ok = write_one(p, "CMakeLists.txt.in", "CMakeLists.txt", slug)
           && write_one(p, "game_CMakeLists.txt.in", "game/CMakeLists.txt", slug)
           && write_one(p, "game.c.in", "game/game.c", slug)
           && write_one(p, "main.c.in", "game/main.c", slug)
           && write_one(p, "gitignore.in", ".gitignore", slug)
           && write_one(p, "spin.lua.in", "assets/scripts/spin.lua", slug);
    if (!ok) return false;
    char v[PROJECT_PATH_MAX];
    snprintf(v, sizeof v, "build/game/%s_game", slug);
    Project_SetString(p, "game_module", v);
    snprintf(v, sizeof v, "cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --target %s_game", slug);
    Project_SetString(p, "game_build", v);
    Project_SetString(p, "game_source", "game");
    snprintf(v, sizeof v, "build/game/%s", slug);
    Project_SetString(p, "game_program", v);
    Project_SetString(p, "main_scene", "scenes/main.scene");
    Log_Info("New project: starter game code in %s/game (Play builds it: F5)", p->root);
    return Project_Save(p);
}
