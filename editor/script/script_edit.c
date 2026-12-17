#include "app/editor.h"
#include "scene/inspector.h"
#include "assets/files.h"
#include "app/external_editor.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include "engine/script.h"
#include "engine/assets.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

// The Lua workflow (editor.h, script_edit.c): the project's .lua files, checked for syntax
// errors when saved; opening one at a line; new scripts; the Script component's drawer.

#define MAX_LUA    512
#define SCAN_EVERY 1.0
#define ROW        24

typedef struct {
    char rel[200];
    long mtime;
    int  size;
    char error[256];      // its syntax error, "" for none
} LuaFile;

static LuaFile lua[MAX_LUA], found[MAX_LUA];
static int     lua_n, found_n;
static double  next_scan;
static char    scanned_root[PROJECT_PATH_MAX];

// Same folders the Files panel leaves out
static bool skipped(const char *name, bool folder, int depth) {
    if (name[0] == '.') return true;
    return folder && depth == 0 && (strcmp(name, "build") == 0 || strncmp(name, "build-", 6) == 0 ||
                                    strcmp(name, "dist") == 0 || strcmp(name, "extern") == 0);
}

static void walk(const char *rel, int depth) {
    if (depth > 12) return;
    FilePathList list = LoadDirectoryFiles(rel[0] ? Project_Path(&ed.project, rel) : ed.project.root);
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        bool folder = DirectoryExists(list.paths[i]);
        if (skipped(name, folder, depth)) continue;
        char child[200];
        if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof child) continue;
        if (folder) walk(child, depth + 1);
        else if (IsFileExtension(name, ".lua") && found_n < MAX_LUA) {
            LuaFile *f = &found[found_n++];
            memset(f, 0, sizeof *f);
            snprintf(f->rel, sizeof f->rel, "%s", child);
            f->mtime = GetFileModTime(list.paths[i]);
            f->size = GetFileLength(list.paths[i]);
        }
    }
    UnloadDirectoryFiles(list);
}

static LuaFile *known(const char *rel) {
    for (int i = 0; i < lua_n; i++) if (strcmp(lua[i].rel, rel) == 0) return &lua[i];
    return NULL;
}

// Compiles f (new or changed). While playing, the game's VM reloads it and reports errors.
static void check(LuaFile *f, const LuaFile *before, bool report) {
    char *text = LoadFileText(Project_Path(&ed.project, f->rel));
    if (!text) return;
    Script_CheckSyntax(text, f->rel, f->error, sizeof f->error);
    UnloadFileText(text);
    if (!report) return;
    if (f->error[0] && (!before || strcmp(before->error, f->error) != 0)) Log_Error("%s", f->error);
    else if (!f->error[0] && before && before->error[0]) Log_Info("Script: %s is fixed", f->rel);
}

void ScriptEdit_Frame(void) {
    if (!ed.has_project) { lua_n = 0; scanned_root[0] = 0; return; }
    if (strcmp(scanned_root, ed.project.root) != 0) {
        snprintf(scanned_root, sizeof scanned_root, "%s", ed.project.root);
        lua_n = 0;
        next_scan = 0;
    }
    if (GetTime() < next_scan) return;
    next_scan = GetTime() + SCAN_EVERY;
    found_n = 0;
    walk("", 0);
    struct ScriptVM *vm = Play_Scripts();
    bool changed = false;
    for (int i = 0; i < found_n; i++) {
        LuaFile *f = &found[i];
        const LuaFile *before = known(f->rel);
        if (before && before->mtime == f->mtime && before->size == f->size) {
            memcpy(f->error, before->error, sizeof f->error);
            continue;
        }
        check(f, before, !vm);
        changed |= before != NULL;
    }
    memcpy(lua, found, (size_t)found_n * sizeof *lua);
    lua_n = found_n;
    if (vm && changed) ScriptVM_ReloadChanged(vm);      // now, and also while paused
}

void ScriptEdit_Rescan(void) { next_scan = 0; }

// A stored script path ("guid:..." or a path) as the file's path in the project
static const char *path_of(const char *stored) {
    const char *p = Asset_IsRef(stored) ? Assets_Resolve(ed.project.root, stored) : stored;
    return p ? p : stored;
}

const char *ScriptEdit_FileError(const char *stored) {
    const LuaFile *f = known(path_of(stored));
    return f && f->error[0] ? f->error : NULL;
}

// Lua shortens long names to "...tail.lua": the project's file that ends that way
static const char *full_rel(const char *rel) {
    if (strncmp(rel, "...", 3) != 0) return rel;
    size_t tail = strlen(rel + 3);
    for (int i = 0; i < lua_n; i++) {
        size_t n = strlen(lua[i].rel);
        if (n >= tail && strcmp(lua[i].rel + n - tail, rel + 3) == 0) return lua[i].rel;
    }
    return rel;
}

static bool open_at(const char *stored, int line, const char *message) {
    if (!ed.has_project || !stored || !stored[0]) return false;
    char rel[256];
    snprintf(rel, sizeof rel, "%s", full_rel(path_of(stored)));
    const char *full = Project_Path(&ed.project, rel);
    if (!FileExists(full)) { Log_Warning("Script: %s is not in the project", rel); return false; }
    if (ExternalEditor_Command()[0]) return ExternalEditor_Open(full, line);   // script_editor in editor.cfg
    return NkScript_Open(rel, line, message);
}

bool ScriptEdit_Open(const char *stored, int line) { return open_at(stored, line, NULL); }

void ScriptEdit_Saved(const char *rel) {
    for (int i = 0; i < lua_n; i++)                  // checked again, even within the same second
        if (strcmp(lua[i].rel, rel) == 0) lua[i].mtime = -1;
    next_scan = 0;
    struct ScriptVM *vm = Play_Scripts();
    if (vm) ScriptVM_MarkChanged(vm, rel);           // and reloaded by the game
}

int ScriptEdit_LuaCount(void) { return lua_n; }
const char *ScriptEdit_LuaAt(int i) { return i >= 0 && i < lua_n ? lua[i].rel : ""; }

bool ScriptEdit_HasLocation(const char *text) {
    char rel[256];
    int line;
    return ExternalEditor_FindLocation(text, rel, sizeof rel, &line);
}

bool ScriptEdit_OpenLocation(const char *text) {
    char rel[256];
    int line;
    return ExternalEditor_FindLocation(text, rel, sizeof rel, &line) && open_at(rel, line, text);
}

static const char *new_script_text =
    "-- @NAME@: an entity script. Each entity running it gets its own 'self' (self.entity,\n"
    "-- self.world). The Lua API is described at the end of engine/include/engine/script.h.\n"
    "\n"
    "local @NAME@ = {}\n"
    "\n"
    "function @NAME@.start(self)\n"
    "end\n"
    "\n"
    "function @NAME@.update(self, dt)\n"
    "end\n"
    "\n"
    "return @NAME@\n";

bool ScriptEdit_New(char *rel, size_t size) {
    if (!ed.has_project) return false;
    const char *folder = "assets/scripts";
    MakeDirectory(Project_Path(&ed.project, folder));
    char name[32] = "Script";
    for (int i = 1; i < 1000; i++) {
        if (i > 1) snprintf(name, sizeof name, "Script%d", i);
        snprintf(rel, size, "%s/%s.lua", folder, name);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    char text[1024];
    size_t n = 0;
    for (const char *p = new_script_text; *p && n < sizeof text - 32; p++) {
        if (strncmp(p, "@NAME@", 6) == 0) { n += (size_t)snprintf(text + n, sizeof text - n, "%s", name); p += 5; }
        else text[n++] = *p;
    }
    text[n] = 0;
    if (!SaveFileText(Project_Path(&ed.project, rel), text)) { Log_Error("Script: cannot write %s", rel); return false; }
    Log_Info("Script: made %s", rel);
    Files_Refresh();
    next_scan = 0;
    return true;
}

// ---------- The Script component's drawer: pick, new, edit, and why it fails ----------

static void set_path(CScript *s, const char *rel) {
    const char *store = AssetDB_RefFor(ed.assets, rel);
    if (strlen(store) < sizeof s->path) snprintf(s->path, sizeof s->path, "%s", store);
}

bool ScriptEdit_Drawer(struct nk_context *ctx, Entity e, void *data) {
    CScript *s = data;
    const char *shown = s->path[0] ? path_of(s->path) : "";
    nk_layout_row_template_begin(ctx, ROW);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 50);
    nk_layout_row_template_push_static(ctx, 50);
    nk_layout_row_template_end(ctx);
    if (nk_combo_begin_label(ctx, lua_n ? "Pick a script..." : "No .lua files yet", NkDropSize(ctx, 320, 300))) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        for (int i = 0; i < lua_n; i++) {
            bool on = strcmp(lua[i].rel, shown) == 0;
            char label[220];
            if (snprintf(label, sizeof label, "%s%s", lua[i].rel, lua[i].error[0] ? "  (error)" : "") < 0) label[0] = '\0';
            if (nk_combo_item_label(ctx, label, NK_TEXT_LEFT) && !on) set_path(s, lua[i].rel);
        }
        nk_combo_end(ctx);
    }
    if (nk_button_label(ctx, "New")) {
        char rel[256];
        if (ScriptEdit_New(rel, sizeof rel)) { set_path(s, rel); ScriptEdit_Open(rel, 1); }
    }
    bool none = !s->path[0];
    if (none) nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Edit")) ScriptEdit_Open(s->path, 0);
    if (none) nk_widget_disable_end(ctx);

    struct ScriptVM *vm = Play_Scripts();
    const char *err = vm ? ScriptVM_EntityError(vm, e) : NULL;
    if (!err && s->path[0]) err = ScriptEdit_FileError(s->path);
    if (err) {
        nk_layout_row_dynamic(ctx, ROW * 2, 1);
        nk_label_colored_wrap(ctx, err, nk_rgb(235, 90, 80));
        if (ScriptEdit_HasLocation(err)) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            if (nk_button_label(ctx, "Go to the error")) ScriptEdit_OpenLocation(err);
        }
    }
    return false;
}
