// Files as Python modules. A module keeps its place for good, so what holds on to it, to its classes or
// to objects of them sees the new version after a reload. If the new version does not run, everything
// that was loaded for it goes back to what it was.
#include "py.h"
#include "pocketpy/common/_generated.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { py_Name name; py_TValue value; } Item;
typedef struct { Item *items; int count, cap; bool failed; } Items;
typedef struct { py_TValue object; py_TypeInfo info; Items items; } OldType;

// What a module was before it was loaded again
typedef struct Undo {
    int      source;
    bool     was_loaded;
    Items    items;
    OldType *types;
    int      type_count;
    int     *imports, import_count;
} Undo;

static bool collect(py_Name name, py_Ref value, void *ctx) {
    Items *all = ctx;
    if (!GROW(all->items, all->count, all->cap, 32)) { all->failed = true; return true; }
    all->items[all->count++] = (Item){ name, *value };
    return true;
}

static Items items_of(py_Ref object) {
    Items all = { 0 };
    py_applydict(object, collect, &all);
    return all;
}

static void restore(py_Ref object, const Items *all) {
    py_cleardict(object);
    for (int i = 0; i < all->count; i++) py_setdict(object, all->items[i].name, &all->items[i].value);
}

static bool is_own_type(const Source *s, const Item *item) {
    return item->value.type == tp_type && ((py_TypeInfo *)py_touserdata((py_Ref)&item->value))->module == s->module;
}

static void free_undo(Undo *u) {
    for (int i = 0; i < u->type_count; i++) free(u->types[i].items.items);
    free(u->types);
    free(u->items.items);
    free(u->imports);
}

static void add_import(Source *s, int source) {
    for (int i = 0; i < s->import_count; i++) if (s->imports[i] == source) return;
    if (GROW(s->imports, s->import_count, s->import_cap, 8)) s->imports[s->import_count++] = source;
}

void Py_Rollback(Py *py, int to) {
    while (py->undo_count > to) {
        Undo *u = &py->undo[--py->undo_count];
        Source *s = &py->sources[u->source];
        s->loading = false;
        s->loaded = u->was_loaded;
        s->stale = u->was_loaded;                             // the next one to import it tries again
        if (u->was_loaded) {
            for (int i = 0; i < u->type_count; i++) {
                OldType *old = &u->types[i];
                *(py_TypeInfo *)py_touserdata(&old->object) = old->info;
                restore(&old->object, &old->items);           // (this also makes the cached __init__ be looked up again)
            }
            restore(s->module, &u->items);
        }
        // Both what it imported before and what the new version does: either one may be what gets mended
        for (int i = 0; i < u->import_count; i++) add_import(s, u->imports[i]);
        free_undo(u);
    }
}

void Py_MarkUndo(Py *py, void (*mark)(py_Ref, void *), void *ctx) {
    for (int i = 0; i < py->undo_count; i++) {
        Undo *u = &py->undo[i];
        for (int k = 0; k < u->items.count; k++) mark(&u->items.items[k].value, ctx);
        for (int t = 0; t < u->type_count; t++) {
            mark(&u->types[t].object, ctx);
            mark(&u->types[t].info.annotations, ctx);
            for (int k = 0; k < u->types[t].items.count; k++) mark(&u->types[t].items.items[k].value, ctx);
        }
    }
}

void Py_CloseModules(Py *py) {
    for (int i = 0; i < py->undo_count; i++) free_undo(&py->undo[i]);
    for (int i = 0; i < py->source_count; i++) free(py->sources[i].imports);
    free(py->undo);
    free(py->sources);
}

// ---------- Names ----------

int Py_FindSource(Py *py, const char *name, bool add) {
    for (int i = 0; i < py->source_count; i++) if (strcmp(py->sources[i].name, name) == 0) return i;
    size_t length = strlen(name);
    if (!add || !length || length >= sizeof py->sources[0].name || !GROW(py->sources, py->source_count, py->source_cap, 16)) return -1;
    Source *s = &py->sources[py->source_count];
    memset(s, 0, sizeof *s);
    memcpy(s->name, name, length + 1);
    // "scripts/a.py" is scripts.a, "lib/__init__.py" is lib. A file that cannot be imported, for the dots
    // in its name or because Python has a module called so, goes by its path.
    size_t end = length > 3 && strcmp(name + length - 3, ".py") == 0 ? length - 3 : length;
    if (end > 9 && strncmp(name + end - 9, "/__init__", 9) == 0) end -= 9;
    bool dots = end == length;
    for (size_t i = 0; i < end; i++) dots = dots || name[i] == '.';
    for (size_t i = 0; i < end; i++) s->key[i] = name[i] == '/' ? '.' : name[i];
    if (dots || load_kPythonLib(s->key) || py_getmodule(s->key)) snprintf(s->key, sizeof s->key, "/%s", name);
    return py->source_count++;
}

static int source_of_module(Py *py, py_GlobalRef module) {
    for (int i = 0; module && i < py->source_count; i++) if (py->sources[i].module == module) return i;
    return -1;
}

static void set_package(py_GlobalRef module, const char *package) {
    py_ModuleInfo *info = py_touserdata(module);
    if (strcmp(info->package->data, package) == 0) return;
    c11_string__delete(info->package);
    info->package = c11_string__new(package);
}

// The names every module has
static void name_module(const Source *s) {
    char package[136];
    snprintf(package, sizeof package, "%s", s->key[0] == '/' ? s->name : s->key);
    size_t length = strlen(s->name);
    bool is_package = length >= 11 && strcmp(s->name + length - 11, "__init__.py") == 0;
    if (!is_package) {
        char *cut = strrchr(package, s->key[0] == '/' ? '/' : '.');
        if (cut) *cut = 0; else package[0] = 0;
        for (char *p = package; *p; p++) if (*p == '/') *p = '.';
    }
    set_package(s->module, package);
    py_newstr(py_emplacedict(s->module, __name__), s->key[0] == '/' ? s->name : s->key);
    py_newstr(py_emplacedict(s->module, __package__), package);
    py_newstr(py_emplacedict(s->module, py_name("__file__")), s->name);
}

// ---------- Running ----------

#define OLD "<old>"                          // in a class that the new version has not made again yet

// Empties a module but for its classes, which the new version fills again (RELOAD_MODE)
static bool begin_again(Py *py, Source *s, Undo *u) {
    u->items = items_of(s->module);
    u->types = calloc((size_t)u->items.count + 1, sizeof *u->types);
    bool ok = u->types && !u->items.failed;
    for (int i = 0; ok && i < u->items.count; i++) {
        const Item *item = &u->items.items[i];
        if (!is_own_type(s, item)) continue;
        bool twice = false;                                   // the class under a second name
        for (int k = 0; k < u->type_count; k++) twice = twice || u->types[k].object._obj == item->value._obj;
        if (twice) continue;
        OldType *old = &u->types[u->type_count++];
        old->object = item->value;
        old->info = *(py_TypeInfo *)py_touserdata(&old->object);
        old->items = items_of(&old->object);
        ok = !old->items.failed;
    }
    if (!ok) return Py_Throw(py, "not enough memory");
    for (int i = 0; i < u->type_count; i++) py_setdict(&u->types[i].object, py_name(OLD), py_None());
    for (int i = 0; i < u->items.count; i++) if (!is_own_type(s, &u->items.items[i])) py_deldict(s->module, u->items.items[i].name);
    return true;
}

// Classes that are not in the new version go
static void drop_old_types(Source *s, const Undo *u) {
    for (int i = 0; i < u->items.count; i++) {
        const Item *item = &u->items.items[i];
        py_ItemRef now = is_own_type(s, item) ? py_getdict(s->module, item->name) : NULL;
        if (now && now->type == tp_type && py_getdict(now, py_name(OLD))) py_deldict(s->module, item->name);
    }
    for (int i = 0; i < u->type_count; i++) py_deldict((py_Ref)&u->types[i].object, py_name(OLD));      // there may still be objects of it
}

bool Py_Execute(Py *py, int source, const char *code) {
    int mark = py->undo_count;
    Source *s = &py->sources[source];
    bool again = s->module != NULL;
    // First, because a mistake here is the likely one, and nothing has changed yet
    if (!py_compile(code, s->name, again ? RELOAD_MODE : EXEC_MODE, false)) { s->stale = s->loaded; return false; }
    py_push(py_retval());
    if (!GROW(py->undo, py->undo_count, py->undo_cap, 8)) return Py_Throw(py, "not enough memory");
    Undo *u = &py->undo[py->undo_count++];
    *u = (Undo){ .source = source, .was_loaded = s->loaded, .imports = s->imports, .import_count = s->import_count };
    s->imports = NULL;
    s->import_count = s->import_cap = 0;
    s->loading = true;
    if (!again) s->module = py_newmodule(s->key);
    bool ok = !again || begin_again(py, s, u);
    if (ok) {
        name_module(s);
        py->load_depth++;
        ok = pk_exec(py_touserdata(py_peek(-1)), s->module);
        py->load_depth--;
    }
    s = &py->sources[source];                                 // the lists may have moved
    if (!ok) {
        Py_Rollback(py, mark);
        return false;
    }
    py_pop();
    drop_old_types(s, &py->undo[mark]);
    s->loading = s->stale = false;
    s->loaded = true;
    if (py->load_depth == 0) {                                // nobody waits for it: this is how it stays
        for (int i = mark; i < py->undo_count; i++) free_undo(&py->undo[i]);
        py->undo_count = mark;
    }
    return true;
}

// ---------- Imports ----------

static int import_file(Py *py, const char *key, int importer);

// scripts.lib.steps: also scripts and scripts.lib have to be there, with it as their 'steps'
static bool set_in_parents(Py *py, const char *key, py_GlobalRef module) {
    char parent[136];
    snprintf(parent, sizeof parent, "%s", key);
    char *dot = strrchr(parent, '.');
    if (!dot) return true;
    *dot = 0;
    py_GlobalRef above = py_getmodule(parent);
    if (!above) {
        if (import_file(py, parent, -1) < 0) return false;    // it may have an __init__.py
        above = py_getmodule(parent);
        if (!above) {
            above = py_newmodule(parent);                     // only a folder
            set_package(above, parent);
        }
    }
    py_setdict(above, py_name(dot + 1), module);
    return set_in_parents(py, parent, above);
}

// 1: imported, 0: no such file, -1: an exception
static int import_file(Py *py, const char *key, int importer) {
    char name[160];
    char *code = NULL;
    int source = -1;
    for (int i = 0; i < py->source_count && source < 0; i++) if (py->sources[i].module && strcmp(py->sources[i].key, key) == 0) source = i;
    if (source < 0 || (py->sources[source].stale && !py->sources[source].loading) || (!py->sources[source].loaded && !py->sources[source].loading)) {
        for (int package = 0; package < 2 && !code; package++) {
            int n = snprintf(name, sizeof name, "%s%s", key, package ? "/__init__.py" : ".py");
            if (n >= (int)sizeof py->sources[0].name) return 0;
            for (size_t i = 0; key[i]; i++) if (name[i] == '.') name[i] = '/';
            code = H->read_file(py->vm, name);
        }
        if (!code) return 0;                                  // (or it is gone)
        source = Py_FindSource(py, name, true);
        if (source < 0) { H->free_text(code); return 0; }
    }
    // Written down first: when the file is mended, what imports it has to run again
    if (importer >= 0) add_import(&py->sources[importer], source);
    if (code) {
        bool ok = Py_Execute(py, source, code);
        H->free_text(code);
        if (!ok) return -1;
    }
    if (!set_in_parents(py, key, py->sources[source].module)) return -1;
    py_assign(py_retval(), py->sources[source].module);
    return 1;
}

int Py_ImportHook(const char *path) {
    static const char *const closed[] = { "stdc", "pkpy", "pickle", "os", "io", "gc", "importlib", "array2d", "dis", NULL };       // of no use here, or not safe
    Py *py = py_of();
    if (!py) return 2;                                        // pocketpy's own, while it starts
    if (py->quiet) return 0;
    for (int i = 0; closed[i]; i++)
        if (strcmp(path, closed[i]) == 0) { py_exception(tp_ImportError, "the module '%s' is not there for scripts", path); return -1; }
    if (load_kPythonLib(path)) return 2;
    py_Frame *frame = pk_current_vm->top_frame;
    int importer = frame ? source_of_module(py, frame->module) : -1;
    char key[300] = "";
    // From the project's folder, then from the folder of the file that imports it
    for (int near = 0; near < 2; near++) {
        const char *package = near && importer >= 0 ? ((py_ModuleInfo *)py_touserdata(py->sources[importer].module))->package->data : "";
        if (near && !package[0]) break;
        int n = snprintf(key, sizeof key, "%s%s%s", package, near ? "." : "", path);
        if (n >= (int)sizeof py->sources[0].key) break;
        int res = import_file(py, key, importer);
        if (res != 0) return res;
        py_GlobalRef there = py_getmodule(key);               // a folder, or a part of Python
        if (there) { py_assign(py_retval(), there); return 1; }
    }
    const char *dot = strrchr(path, '.');
    if (dot) {
        // An attribute that a module does not have is looked for as a file, too
        char parent[300];
        snprintf(parent, sizeof parent, "%.*s", (int)(dot - path), path);
        if (py_getmodule(parent)) return 0;
    }
    py_exception(tp_ImportError, "cannot import '%s': there is no such file in the project, and Python here has only a small part of its library", path);
    return -1;
}

// ---------- Hot reload ----------

int Py_Affected(void *state, const char *name, char (*paths)[128], int max) {
    Py *py = state;
    int n = 0, changed = Py_FindSource(py, name, false);
    bool *hit = changed >= 0 ? calloc((size_t)py->source_count, sizeof *hit) : NULL;
    if (!hit) return 0;
    hit[changed] = true;
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < py->source_count; i++)
            for (int k = 0; !hit[i] && k < py->sources[i].import_count; k++)
                if (hit[py->sources[i].imports[k]]) hit[i] = more = true;
    }
    for (int i = 0; i < py->source_count; i++) if (hit[i] && py->sources[i].loaded) py->sources[i].stale = true;
    for (int i = 0; i < py->module_count && n < max; i++)
        if (hit[py->modules[i].source]) snprintf(paths[n++], sizeof paths[0], "%s", py->modules[i].path);
    free(hit);
    return n;
}
