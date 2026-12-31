#include "app/project_template.h"
#include "engine/version.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/config.h"
#include "engine/terrain.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TEMPLATES 32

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
    static const char *taken[] = { "engine", "engine_shared", "raylib", "lua_core", "eb_bindgen", "quickjs", "ebscript_js", "pocketpy", "ebscript_py", "game", "uninstall" };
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

// Where this version's engine source goes when it is downloaded (no trailing slash; the files are in its "source" folder):
// %LOCALAPPDATA%\EndBullet\engine-source\<version> on Windows, ~/.local/share/endbullet/engine-source/<version> elsewhere.
const char *ProjectTemplate_SourceDownloadFolder(void) {
    static char dir[1024];
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    if (base && base[0]) snprintf(dir, sizeof dir, "%s\\EndBullet\\engine-source\\" EB_VERSION_STRING, base);
#else
    const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (data && data[0]) snprintf(dir, sizeof dir, "%s/endbullet/engine-source/" EB_VERSION_STRING, data);
    else if (home && home[0]) snprintf(dir, sizeof dir, "%s/.local/share/endbullet/engine-source/" EB_VERSION_STRING, home);
#endif
    return dir;
}

// The engine's source, which a game with its own code builds: "source" next to an installed editor (or a folder up, from
// direct3d\), then the copy downloaded for this version, else the folder this editor was built from.
// With forward slashes, as CMake wants them.
static const char *engine_dir(void) {
    static char dir[1024];
    char downloaded[1100];
    snprintf(downloaded, sizeof downloaded, "%s/source", ProjectTemplate_SourceDownloadFolder());
    const char *shipped[] = { "source", "../source", NULL };
    for (int i = 0; i < 4; i++) {
        char top[1200];
        if (i < 2) snprintf(dir, sizeof dir, "%s%s", GetApplicationDirectory(), shipped[i]);
        else if (i == 2) snprintf(dir, sizeof dir, "%s", ProjectTemplate_SourceDownloadFolder()[0] ? downloaded : "");
        else break;
        if (!dir[0]) continue;
        snprintf(top, sizeof top, "%s/CMakeLists.txt", dir);
        if (FileExists(top)) {
            for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
            return dir;
        }
    }
    snprintf(dir, sizeof dir, "%s", EB_SOURCE_DIR);
    return dir;
}

const char *ProjectTemplate_SourceHelp(void) {
    static char text[1500];
    snprintf(text, sizeof text,
        "C game code needs the engine's source, which is not installed. To get it:\n"
        "  1. In the editor: Edit > Settings > Build tools > \"Get the engine source\" (needs an internet connection), or\n"
        "  2. Download EndBullet-" EB_VERSION_STRING "-engine-source.tar.gz from https://github.com/Greddode/EndBullet/releases/tag/v" EB_VERSION_STRING "\n"
        "     and unpack it so that the folder \"source\" holds CMakeLists.txt, into %s\n"
        "Then you also need CMake and a C compiler (Settings > Build tools).",
        ProjectTemplate_SourceDownloadFolder());
    return text;
}

bool ProjectTemplate_CanWriteCode(void) {
    char top[1100];
    snprintf(top, sizeof top, "%s/CMakeLists.txt", engine_dir());
    return FileExists(top);
}

// The template with @NAME@, @SLUG@ and @ENGINE@ filled in.
static char *fill(const char *text, const char *name, const char *slug) {
    const char *keys[] = { "@NAME@", "@SLUG@", "@ENGINE@" };
    const char *vals[] = { name, slug, engine_dir() };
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

static bool write_one(const Project *project, const char *tmpl, const char *rel, const char *slug) {
    char dst[PROJECT_PATH_MAX * 2];
    snprintf(dst, sizeof dst, "%s", Project_Path(project, rel));
    if (FileExists(dst)) return true;                       // never overwrite the person's code
    char src[1024];
    int n = snprintf(src, sizeof src, "%s/%s", template_dir(), tmpl);
    if (n < 0 || (size_t)n >= sizeof src) { Log_Error("New project: the template path is too long"); return false; }
    int size = 0;                                            // a binary file (an image) is copied as it is
    unsigned char *data = LoadFileData(src, &size);
    if (data && memchr(data, 0, (size_t)size)) {
        char folder[PROJECT_PATH_MAX * 2];
        snprintf(folder, sizeof folder, "%s", GetDirectoryPath(dst));
        bool copied = SaveFile_MakeFolder(folder) && SaveFileData(dst, data, size);
        UnloadFileData(data);
        if (!copied) Log_Error("New project: could not write %s", dst);
        return copied;
    }
    UnloadFileData(data);
    char *text = LoadFileText(src);
    if (!text) { Log_Error("New project: the template %s is missing", src); return false; }
    char *out = fill(text, project->name, slug);
    UnloadFileText(text);
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", GetDirectoryPath(dst));
    bool ok = out && SaveFile_MakeFolder(dir) && SaveFileText(dst, out);
    free(out);
    if (!ok) Log_Error("New project: could not write %s", dst);
    return ok;
}

// ---------- The templates ----------

static ProjectTemplateInfo found[MAX_TEMPLATES];
static int  found_count;
static bool scanned;

static int by_order(const void *a, const void *b) {
    const ProjectTemplateInfo *x = a, *y = b;
    if (x->order != y->order) return x->order < y->order ? -1 : 1;
    int c = strcmp(x->name, y->name);
    return c ? c : strcmp(x->id, y->id);
}

void ProjectTemplate_Rescan(void) {
    char root[1100];
    snprintf(root, sizeof root, "%s/projects", template_dir());
    found_count = 0;
    scanned = true;
    if (!DirectoryExists(root)) return;
    FilePathList list = LoadDirectoryFiles(root);
    for (unsigned i = 0; i < list.count && found_count < MAX_TEMPLATES; i++) {
        const char *id = GetFileName(list.paths[i]);
        char path[1200];
        if (id[0] == '.' || !DirectoryExists(list.paths[i]) || strlen(id) >= sizeof found[0].id) continue;
        snprintf(path, sizeof path, "%s/template.cfg", list.paths[i]);
        Config cfg;
        if (!Config_Load(&cfg, path)) continue;               // not a template
        ProjectTemplateInfo *t = &found[found_count];
        memset(t, 0, sizeof *t);
        snprintf(t->id, sizeof t->id, "%s", id);
        snprintf(t->name, sizeof t->name, "%s", Config_Get(&cfg, "name", id));
        snprintf(t->description, sizeof t->description, "%s", Config_Get(&cfg, "description", ""));
        snprintf(t->terrain, sizeof t->terrain, "%s", Config_Get(&cfg, "terrain", ""));
        t->order = Config_GetInt(&cfg, "order", 100, -1000, 1000);
        snprintf(path, sizeof path, "%s/thumbnail.png", list.paths[i]);
        if (FileExists(path) && strlen(path) < sizeof t->thumbnail) strcpy(t->thumbnail, path);
        found_count++;
    }
    UnloadDirectoryFiles(list);
    qsort(found, (size_t)found_count, sizeof *found, by_order);
}

int ProjectTemplate_Count(void) {
    if (!scanned) ProjectTemplate_Rescan();
    return found_count;
}

const ProjectTemplateInfo *ProjectTemplate_Get(int index) {
    return index >= 0 && index < ProjectTemplate_Count() ? &found[index] : NULL;
}

int ProjectTemplate_Find(const char *id) {
    for (int i = 0; i < ProjectTemplate_Count(); i++) if (strcmp(found[i].id, id) == 0) return i;
    return -1;
}

// ---------- Copying one ----------

static bool is_text(const char *name) {
    return IsFileExtension(name, ".lua;.js;.mjs;.py;.cpp;.cc;.cxx;.hpp;.hh;.hxx;.inl;.rs;.toml;.scene;.prefab;.md;.txt;.json;.cfg;.obj;.mtl;.c;.h;.in;.gitignore");
}

// from: a template's files folder (or a folder in it); rel: the same place in the project
static bool copy_files(Project *project, const char *from, const char *rel, const char *slug) {
    FilePathList list = LoadDirectoryFiles(from);
    bool ok = true;
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        char sub[PROJECT_PATH_MAX];
        if (snprintf(sub, sizeof sub, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof sub) { ok = false; continue; }
        if (DirectoryExists(list.paths[i])) { ok = copy_files(project, list.paths[i], sub, slug) && ok; continue; }
        char dst[PROJECT_PATH_MAX * 2];
        snprintf(dst, sizeof dst, "%s", Project_Path(project, sub));
        if (FileExists(dst)) continue;                          // never overwrite the person's file
        char dir[PROJECT_PATH_MAX * 2];
        snprintf(dir, sizeof dir, "%s", GetDirectoryPath(dst));
        bool wrote = false;
        if (SaveFile_MakeFolder(dir)) {
            if (is_text(name)) {
                char *text = LoadFileText(list.paths[i]);
                char *out = text ? fill(text, project->name, slug) : NULL;
                if (text) UnloadFileText(text);
                wrote = out && SaveFileText(dst, out);
                free(out);
            } else {
                int n = 0;
                unsigned char *data = LoadFileData(list.paths[i], &n);
                wrote = data && SaveFileData(dst, data, (unsigned)n);
                if (data) UnloadFileData(data);
            }
        }
        if (!wrote) { Log_Error("New project: could not write %s", dst); ok = false; }
    }
    UnloadDirectoryFiles(list);
    return ok;
}

bool ProjectTemplate_Write(Project *project, const char *template_id, bool c_code) {
    char slug[64];
    slug_of(project->name, slug, sizeof slug);
    int at = ProjectTemplate_Find(template_id ? template_id : "");
    if (at < 0) {
        Log_Warning("New project: no template called \"%s\"; using \"%s\"", template_id ? template_id : "", PROJECT_TEMPLATE_DEFAULT);
        at = ProjectTemplate_Find(PROJECT_TEMPLATE_DEFAULT);
    }
    bool ok = write_one(project, "gitignore.in", ".gitignore", slug);
    if (at >= 0) {
        char files[1300];
        snprintf(files, sizeof files, "%s/projects/%s/files", template_dir(), found[at].id);
        if (DirectoryExists(files)) ok = copy_files(project, files, "", slug) && ok;
        else Log_Error("New project: the template %s has no files folder", found[at].id);
        if (found[at].terrain[0] && !FileExists(Project_Path(project, found[at].terrain))) {   // so the scene's Terrain finds its file
            Terrain *terrain = Terrain_Create(512, 1.0f);
            if (terrain) Terrain_SetGround(terrain, TERRAIN_GROUND_NEW);
            char dir[PROJECT_PATH_MAX * 2];
            snprintf(dir, sizeof dir, "%s", GetDirectoryPath(Project_Path(project, found[at].terrain)));
            if (!terrain || !SaveFile_MakeFolder(dir) || !Terrain_Save(terrain, Project_Path(project, found[at].terrain))) {
                Log_Error("New project: could not make the terrain %s", found[at].terrain);
                ok = false;
            }
            if (terrain) Terrain_Free(terrain);
        }
        Log_Info("New project: from the template %s", found[at].name);
    } else {
        Log_Error("New project: there are no project templates in %s", template_dir());
        ok = false;
    }
    Project_SetString(project, "main_scene", "scenes/main.scene");
    if (!c_code) {
        Project_SetString(project, "game_module", PROJECT_BUILTIN_GAME);
        Project_SetString(project, "game_program", PROJECT_BUILTIN_GAME);
        Log_Info("New project: it runs on the built-in game; add behaviour with Lua scripts");
        return Project_Save(project) && ok;
    }
    ok = write_one(project, "CMakeLists.txt.in", "CMakeLists.txt", slug) && ok
      && write_one(project, "game_CMakeLists.txt.in", "game/CMakeLists.txt", slug)
      && write_one(project, "game.c.in", "game/game.c", slug)
      && write_one(project, "main.c.in", "game/main.c", slug);
    if (!ok) return false;
    char v[PROJECT_PATH_MAX];
    snprintf(v, sizeof v, "build/game/%s_game", slug);
    Project_SetString(project, "game_module", v);
    snprintf(v, sizeof v, "cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --target %s_game", slug);
    Project_SetString(project, "game_build", v);
    Project_SetString(project, "game_source", "game");
    snprintf(v, sizeof v, "build/game/%s", slug);
    Project_SetString(project, "game_program", v);
    Log_Info("New project: starter game code in %s/game (Play builds it: F5)", project->root);
    return Project_Save(project);
}
