#include "app/editor.h"
#include "ui/nk_palette.h"
#include "scene/inspector.h"
#include "assets/files.h"
#include "app/external_editor.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include "engine/script.h"
#include "engine/graph.h"
#include "script/graph_edit.h"
#include "script/script_types.h"
#include "script/native_scripts.h"
#include "engine/assets.h"
#include "engine/log.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

// Scripts (editor.h, script_edit.c): the project's script files, checked for syntax
// errors when saved; opening one at a line; new scripts; the Script component's drawer.

#define MAX_SCRIPTS    512
#define SCRIPT_FILES ".lua;.js;.mjs;.py;.cpp;.cc;.cxx;.rs;.vcode"
#define NATIVE_FILES ".cpp;.cc;.cxx;.rs"    // built all together: native_scripts.c knows their errors
#define SCAN_EVERY 1.0
#define ROW        24

typedef struct {
    char rel[200];
    long mtime;
    int  size;
    char error[256];      // its syntax error, "" for none
} ScriptFile;

static ScriptFile scripts[MAX_SCRIPTS], found[MAX_SCRIPTS];
static int     script_count, found_n;
static double  next_scan;
static char    scanned_root[PROJECT_PATH_MAX];

// Same folders the Files panel leaves out
static bool skipped(const char *name, bool folder, int depth) {
    if (name[0] == '.') return true;
    return folder && depth == 0 && (strcmp(name, "build") == 0 || strncmp(name, "build-", 6) == 0 ||
                                    strcmp(name, "dist") == 0 || strcmp(name, "extern") == 0 || strcmp(name, "node_modules") == 0);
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
        else if (IsFileExtension(name, SCRIPT_FILES) && found_n < MAX_SCRIPTS) {
            ScriptFile *f = &found[found_n++];
            memset(f, 0, sizeof *f);
            snprintf(f->rel, sizeof f->rel, "%s", child);
            f->mtime = GetFileModTime(list.paths[i]);
            f->size = GetFileLength(list.paths[i]);
        }
    }
    UnloadDirectoryFiles(list);
}

static ScriptFile *known(const char *rel) {
    for (int i = 0; i < script_count; i++) if (strcmp(scripts[i].rel, rel) == 0) return &scripts[i];
    return NULL;
}

// Python under the project's tools folder is for the computer's own Python, which knows more of the language than the
// game's: no errors about it
bool ScriptEdit_Checked(const char *rel) {
    return !(IsFileExtension(rel, ".py") && (strncmp(rel, "tools/", 6) == 0 || strncmp(rel, "tools\\", 6) == 0));
}

// Compiles f (new or changed). While playing, the game's VM reloads it and reports errors.
static void check(ScriptFile *f, const ScriptFile *before, bool report) {
    if (IsFileExtension(f->rel, NATIVE_FILES) || !ScriptEdit_Checked(f->rel)) return;
    if (IsFileExtension(f->rel, ".vcode")) {                      // a visual script: does it compile?
        char reason[200] = "";
        char *code = Graph_CompileFile(Project_Path(&ed.project, f->rel), reason, sizeof reason);
        bool ok = code != NULL;
        free(code);
        if (ok) f->error[0] = 0;
        else snprintf(f->error, sizeof f->error, "%.100s: %.140s", f->rel, reason[0] ? reason : "cannot read the file");
        if (!report) return;
    } else {
    char *text = LoadFileText(Project_Path(&ed.project, f->rel));
    if (!text) return;
    Script_CheckSyntax(text, f->rel, f->error, sizeof f->error);
    UnloadFileText(text);
    }
    if (!report) return;
    if (f->error[0] && (!before || strcmp(before->error, f->error) != 0)) Log_Error("%s", f->error);
    else if (!f->error[0] && before && before->error[0]) Log_Info("Script: %s is fixed", f->rel);
}

void ScriptEdit_Frame(void) {
    if (!ed.has_project) { script_count = 0; scanned_root[0] = 0; return; }
    if (strcmp(scanned_root, ed.project.root) != 0) {
        snprintf(scanned_root, sizeof scanned_root, "%s", ed.project.root);
        script_count = 0;
        next_scan = 0;
    }
    if (GetTime() < next_scan) return;
    next_scan = GetTime() + SCAN_EVERY;
    found_n = 0;
    walk("", 0);
    struct ScriptVM *vm = Play_Scripts();
    bool changed = false;
    for (int i = 0; i < found_n; i++) {
        ScriptFile *f = &found[i];
        const ScriptFile *before = known(f->rel);
        if (before && before->mtime == f->mtime && before->size == f->size) {
            memcpy(f->error, before->error, sizeof f->error);
            continue;
        }
        check(f, before, !vm);
        changed |= before != NULL;
    }
    memcpy(scripts, found, (size_t)found_n * sizeof *scripts);
    script_count = found_n;
    if (vm && changed) ScriptVM_ReloadChanged(vm);      // now, and also while paused
    bool js = false, python = false;
    for (int i = 0; i < script_count; i++) {
        js |= IsFileExtension(scripts[i].rel, ".js;.mjs");
        python |= IsFileExtension(scripts[i].rel, ".py");
    }
    if (js || python) ScriptTypes_Update(ed.project.root, js, python);
}

void ScriptEdit_Rescan(void) { next_scan = 0; }

// A stored script path ("guid:..." or a path) as the file's path in the project
static const char *path_of(const char *stored) {
    const char *p = Asset_IsRef(stored) ? Assets_Resolve(ed.project.root, stored) : stored;
    return p ? p : stored;
}

const char *ScriptEdit_FileError(const char *stored) {
    const ScriptFile *f = known(path_of(stored));
    if (f && IsFileExtension(f->rel, NATIVE_FILES)) return NativeScripts_FileError(f->rel);
    return f && f->error[0] ? f->error : NULL;
}

// Lua shortens long names to "...tail.lua": the project's file that ends that way
static const char *full_rel(const char *rel) {
    if (strncmp(rel, "...", 3) != 0) return rel;
    size_t tail = strlen(rel + 3);
    for (int i = 0; i < script_count; i++) {
        size_t n = strlen(scripts[i].rel);
        if (n >= tail && strcmp(scripts[i].rel + n - tail, rel + 3) == 0) return scripts[i].rel;
    }
    return rel;
}

static bool open_at(const char *stored, int line, const char *message) {
    if (!ed.has_project || !stored || !stored[0]) return false;
    char rel[256];
    snprintf(rel, sizeof rel, "%s", full_rel(path_of(stored)));
    const char *full = Project_Path(&ed.project, rel);
    if (!FileExists(full)) { Log_Warning("Script: %s is not in the project", rel); return false; }
    if (IsFileExtension(rel, ".vcode")) return NkGraph_Open(rel);
    if (ExternalEditor_Command()[0]) return ExternalEditor_Open(full, line);   // script_editor in editor.cfg
    return NkScript_Open(rel, line, message);
}

bool ScriptEdit_Open(const char *stored, int line) { return open_at(stored, line, NULL); }

void ScriptEdit_Saved(const char *rel) {
    for (int i = 0; i < script_count; i++)                  // checked again, even within the same second
        if (strcmp(scripts[i].rel, rel) == 0) scripts[i].mtime = -1;
    next_scan = 0;
    struct ScriptVM *vm = Play_Scripts();
    if (vm) ScriptVM_MarkChanged(vm, rel);           // and reloaded by the game
}

int ScriptEdit_Count(void) { return script_count; }
const char *ScriptEdit_At(int i) { return i >= 0 && i < script_count ? scripts[i].rel : ""; }

// "assets/graphs/Move.vcode:12:" in an error: a line of the Lua a visual script compiles to
static bool find_graph_location(const char *text, char *path, size_t size, int *line) {
    for (const char *p = text ? strstr(text, ".vcode:") : NULL; p; p = strstr(p + 1, ".vcode:")) {
        const char *d = p + 7;
        if (!isdigit((unsigned char)*d)) continue;
        int l = 0;
        while (isdigit((unsigned char)*d)) l = l * 10 + (*d++ - '0');
        if (*d != ':') continue;
        const char *s = p;
        while (s > text && !strchr(" \t\"'([<", s[-1])) s--;
        size_t len = (size_t)(p + 6 - s);
        if (*s == '@') { s++; len--; }
        if (len == 0 || len >= size) continue;
        memcpy(path, s, len);
        path[len] = 0;
        *line = l;
        return true;
    }
    return false;
}

bool ScriptEdit_HasLocation(const char *text) {
    char rel[256];
    int line;
    return ExternalEditor_FindLocation(text, rel, sizeof rel, &line) || find_graph_location(text, rel, sizeof rel, &line);
}

// The node that wrote a line of a visual script's Lua is selected in the Graph panel
static bool open_graph_line(const char *rel, int line) {
    if (!NkGraph_Open(rel)) return false;
    GraphDoc *d = GraphEdit_At(GraphEdit_Find(rel));
    GraphLineMap map = {0};
    char err[128];
    char *code = d ? Graph_CompileLua(d->graph, &map, err, sizeof err) : NULL;
    if (code) {
        int node = line >= 1 && line <= map.count ? map.node[line - 1] : 0;
        GraphNode *n = node ? Graph_FindNode(d->graph, node) : NULL;
        if (n) { GraphEdit_Select(d, node, false); d->pan_x = 120 - n->x; d->pan_y = 120 - n->y; d->error_node = node; }
        Graph_FreeLineMap(&map);
        free(code);
    }
    return true;
}

bool ScriptEdit_OpenLocation(const char *text) {
    char rel[256];
    int line;
    if (find_graph_location(text, rel, sizeof rel, &line)) {
        const char *full = full_rel(rel);
        return open_graph_line(full, line);
    }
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

// For JavaScript a class: "extends EntityScript" lets a code editor complete this.entity and world
static const char *new_js_text =
    "// @NAME@: an entity script. Each entity running it gets its own object (this.entity, this.world).\n"
    "// It has the same functions as Lua; endbullet.d.ts in the project's folder lists them.\n"
    "\n"
    "export default class @NAME@ extends EntityScript {\n"
    "    start() {\n"
    "    }\n"
    "\n"
    "    /** @param {number} dt seconds since the last frame */\n"
    "    update(dt) {\n"
    "    }\n"
    "}\n";

static const char *new_py_text =
    "# @NAME@: an entity script. Each entity running it gets its own object (self.entity, self.world).\n"
    "# It has the same functions as Lua; endbullet.pyi in the project's folder lists them.\n"
    "\n"
    "\n"
    "class @NAME@(EntityScript):\n"
    "    def start(self):\n"
    "        pass\n"
    "\n"
    "    def update(self, dt):\n"
    "        pass\n";

static const char *new_cpp_text =
    "// @NAME@: an entity script. Each entity running it gets its own object (entity, world).\n"
    "// It has the same functions as Lua; build/native/generated in the project's folder lists them.\n"
    "#include <endbullet.hpp>\n"
    "using namespace eb;\n"
    "\n"
    "struct @NAME@ : EntityScript {\n"
    "    void start() override {\n"
    "    }\n"
    "\n"
    "    void update(double dt) override {\n"
    "    }\n"
    "};\n"
    "EB_ENTITY_SCRIPT(@NAME@)\n";

static const char *new_rust_text =
    "// @NAME@: an entity script. Each entity running it gets its own @NAME@.\n"
    "// It has the same functions as Lua; build/native/generated/endbullet in the project's folder lists them.\n"
    "use endbullet::prelude::*;\n"
    "\n"
    "struct @NAME@ {\n"
    "    entity: Entity,\n"
    "}\n"
    "\n"
    "impl EntityScript for @NAME@ {\n"
    "    fn new(entity: Entity) -> Self {\n"
    "        @NAME@ { entity }\n"
    "    }\n"
    "\n"
    "    fn start(&mut self) {\n"
    "    }\n"
    "\n"
    "    fn update(&mut self, dt: f32) {\n"
    "    }\n"
    "}\n"
    "entity_script!(@NAME@);\n";

static const struct { const char *name, *ext, *const *text; } languages[] = {
    { "Lua", ".lua", &new_script_text }, { "JavaScript", ".js", &new_js_text }, { "Python", ".py", &new_py_text }, { "C++", ".cpp", &new_cpp_text }, { "Rust", ".rs", &new_rust_text },
};
#define LANGUAGES ((int)(sizeof languages / sizeof *languages))

const char *ScriptEdit_LanguageName(int i) { return i >= 0 && i < LANGUAGES ? languages[i].name : NULL; }

bool ScriptEdit_New(int language, char *rel, size_t size) {
    if (!ed.has_project || !ScriptEdit_LanguageName(language)) return false;
    const char *ext = languages[language].ext;
    const char *folder = "assets/scripts";
    MakeDirectory(Project_Path(&ed.project, folder));
    char name[32] = "Script";
    for (int i = 1; i < 1000; i++) {
        if (i > 1) snprintf(name, sizeof name, "Script%d", i);
        snprintf(rel, size, "%s/%s%s", folder, name, ext);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    char text[1024];
    size_t n = 0;
    for (const char *p = *languages[language].text; *p && n < sizeof text - 32; p++) {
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
    const char *store = AssetDatabase_RefFor(ed.assets, rel);
    if (strlen(store) < sizeof s->path) snprintf(s->path, sizeof s->path, "%s", store);
}

bool ScriptEdit_Drawer(struct nk_context *ctx, Entity entity, void *data) {
    CScript *s = data;
    const char *shown = s->path[0] ? path_of(s->path) : "";
    nk_layout_row_template_begin(ctx, ROW);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 64);
    nk_layout_row_template_push_static(ctx, 50);
    nk_layout_row_template_end(ctx);
    if (nk_combo_begin_label(ctx, script_count ? "Pick a script..." : "No scripts yet", NkDropSize(ctx, 320, 300))) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        for (int i = 0; i < script_count; i++) {
            bool on = strcmp(scripts[i].rel, shown) == 0;
            char label[220];
            if (snprintf(label, sizeof label, "%s%s", scripts[i].rel, ScriptEdit_FileError(scripts[i].rel) ? "  (error)" : "") < 0) label[0] = '\0';
            if (nk_combo_item_label(ctx, label, NK_TEXT_LEFT) && !on) set_path(s, scripts[i].rel);
        }
        nk_combo_end(ctx);
    }
    if (nk_combo_begin_label(ctx, "New", NkDropSize(ctx, 160, 24 + LANGUAGES * 28))) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        for (int i = 0; i < LANGUAGES; i++) {
            char rel[256];
            if (nk_combo_item_label(ctx, TextFormat("%s script", languages[i].name), NK_TEXT_LEFT) && ScriptEdit_New(i, rel, sizeof rel)) { set_path(s, rel); ScriptEdit_Open(rel, 1); }
        }
        nk_combo_end(ctx);
    }
    bool none = !s->path[0];
    if (none) nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Edit")) ScriptEdit_Open(s->path, 0);
    if (none) nk_widget_disable_end(ctx);

    struct ScriptVM *vm = Play_Scripts();
    const char *err = vm ? ScriptVM_EntityError(vm, entity) : NULL;
    if (!err && s->path[0]) err = ScriptEdit_FileError(s->path);
    if (err) {
        nk_layout_row_dynamic(ctx, ROW * 2, 1);
        nk_label_colored_wrap(ctx, err, Pal()->red);
        if (ScriptEdit_HasLocation(err)) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            if (nk_button_label(ctx, "Go to the error")) ScriptEdit_OpenLocation(err);
        }
    }
    return false;
}
