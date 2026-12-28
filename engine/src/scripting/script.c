// Script VMs: what every script language shares (script_language.h). Entity scripts (the Script
// component), reading and watching files, hot reload and errors. Lua itself is in script_lua.c.
#include "engine/script.h"
#include "engine/script_language.h"
#include "engine/scene.h"
#include "engine/log.h"
#include "engine/crash.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/graph.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The Script component ----------

static const FieldInfo script_fields[] = {
    REFLECT_FIELD(CScript, path, FIELD_ASSET, .tooltip = "A script file in the project (a .lua file returns a table)"),
    REFLECT_FIELD(CScript, enabled, FIELD_BOOL),
};
static const CScript script_defaults = { "", true };

const TypeInfo CScriptType = {
    .name = "Script", .size = (uint32_t)sizeof(CScript), .align = (uint32_t)_Alignof(CScript),
    .fields = script_fields, .field_count = (int)(sizeof script_fields / sizeof *script_fields),
    .defaults = &script_defaults,
};

ComponentId Script_Register(World *world) { return World_RegisterComponent(world, &CScriptType); }

// ---------- Languages ----------

static const ScriptLanguage *languages[SCRIPT_MAX_LANGUAGES] = { &script_lua };
static int language_count = 1;

int Script_LanguageCount(void) { return language_count; }
const ScriptLanguage *Script_LanguageAt(int i) { return i >= 0 && i < language_count ? languages[i] : NULL; }

static int registered(const char *path) {
    for (int i = 0; i < language_count; i++) if (IsFileExtension(path, languages[i]->extensions)) return i;
    return -1;
}

// Loads the language's library if that is what is missing
static int language_of(const char *path) {
    int i = registered(path);
    return i < 0 && ScriptRuntime_Load(path) ? registered(path) : i;
}

const ScriptLanguage *Script_LanguageOf(const char *path) { return Script_LanguageAt(language_of(path)); }

bool Script_RegisterLanguage(const ScriptLanguage *language) {
    if (language->version != SCRIPT_LANGUAGE_VERSION) {
        Log_Error("Script: %s was built for another version of the engine (%d, this one is %d)", language->name, language->version, SCRIPT_LANGUAGE_VERSION);
        return false;
    }
    char list[128];
    snprintf(list, sizeof list, "%s", language->extensions);
    for (char *ext = list; ext && *ext;) {
        char *next = strchr(ext, ';');
        if (next) *next++ = 0;
        char file[136];
        snprintf(file, sizeof file, "a%s", ext);              // a name with that extension
        const ScriptLanguage *other = Script_LanguageAt(registered(file));
        if (other == language) return true;                   // again: nothing to do
        if (other) { Log_Error("Script: %s files belong to %s already", ext, other->name); return false; }
        ext = next;
    }
    if (language_count == SCRIPT_MAX_LANGUAGES) { Log_Error("Script: too many script languages"); return false; }
    languages[language_count++] = language;
    return true;
}

// The VM's state of a language, made when it is first needed. NULL (reported) if it cannot start.
static void *state_of(ScriptVM *vm, int language) {
    if (!vm->states[language]) vm->states[language] = languages[language]->create(vm, &vm->limits);
    return vm->states[language];
}

// ---------- Errors ----------

void Script_ReportError(ScriptVM *vm, const char *message) {
    snprintf(vm->last_error, sizeof vm->last_error, "%s", message);
    Log_Error("%s", vm->last_error);
    Crash_ScriptError(vm->last_error);
    vm->errors++;
}

int ScriptVM_ErrorCount(const ScriptVM *vm) { return vm->errors; }

// ---------- Life ----------

ScriptVM *ScriptVM_Create(World *world, const ScriptVMOptions *opt) {
    ScriptVM *vm = calloc(1, sizeof *vm);
    if (!vm) return NULL;
    vm->w = world;
    if (opt) vm->limits = *opt;
    Scene_Register(world);
    vm->script_id = Script_Register(world);
    if (!state_of(vm, 0)) { free(vm); return NULL; }          // Lua: the engine's own script modules need it
    return vm;
}

void ScriptVM_Destroy(ScriptVM *vm) {
    if (!vm) return;
    ScriptVM_StopAll(vm);
    for (int i = language_count - 1; i >= 0; i--)             // Lua last: the others may hold on to its values
        if (vm->states[i]) {
            languages[i]->destroy(vm->states[i]);
            vm->states[i] = NULL;                             // Lua may still drop functions of it
        }
    free(vm->files);
    free(vm->run);
    free(vm);
}

World *ScriptVM_World(const ScriptVM *vm) { return vm->w; }
void   ScriptVM_SetTerrain(ScriptVM *vm, struct Terrain *terrain) { vm->terrain = terrain; }
void   ScriptVM_SetBaseDir(ScriptVM *vm, const char *dir) { snprintf(vm->base, sizeof vm->base, "%s", dir ? dir : ""); }
int    ScriptVM_RunningCount(const ScriptVM *vm) {
    int n = 0;
    for (int i = 0; i < vm->run_count; i++) n += !vm->run[i].parked;
    return n;
}

size_t ScriptVM_MemoryUsed(const ScriptVM *vm) {
    size_t total = 0;
    for (int i = 0; i < language_count; i++) if (vm->states[i]) total += languages[i]->memory_used(vm->states[i]);
    return total;
}

// ---------- Files ----------

static const char *full_path(const ScriptVM *vm, const char *path, char *buf, size_t size) {
    if (Asset_IsRef(path)) {                      // "guid:..." from the editor: the file's path now
        const char *p = Assets_Resolve(vm->base, path);
        if (p) path = p;
    }
    if (!vm->base[0] || path[0] == '/' || (path[0] && path[1] == ':')) snprintf(buf, size, "%s", path);
    else snprintf(buf, size, "%s/%s", vm->base, path);
    return buf;
}

const char *ScriptVM_ShownName(const ScriptVM *vm, const char *path) {
    const char *shown = Asset_IsRef(path) ? Assets_Resolve(vm->base, path) : NULL;
    return shown ? shown : path;
}

static ScriptFile *watched(ScriptVM *vm, const char *path) {
    for (int i = 0; i < vm->file_count; i++)
        if (strcmp(vm->files[i].path, path) == 0) return &vm->files[i];
    return NULL;
}

// Notes the file's time and size as they are now. NULL when out of memory.
static ScriptFile *watch(ScriptVM *vm, const char *path, bool module) {
    char full[1024];
    full_path(vm, path, full, sizeof full);
    ScriptFile *f = watched(vm, path);
    if (!f) {
        if (vm->file_count == vm->file_cap) {
            int cap = vm->file_cap ? vm->file_cap * 2 : 16;
            ScriptFile *n = realloc(vm->files, (size_t)cap * sizeof *n);
            if (!n) return NULL;
            vm->files = n;
            vm->file_cap = cap;
        }
        f = &vm->files[vm->file_count++];
        memset(f, 0, sizeof *f);
        snprintf(f->path, sizeof f->path, "%s", path);
    }
    f->module = f->module || module;
    f->mtime = VirtualFiles_Exists(full) ? VirtualFiles_ModTime(full) : 0;
    f->size = VirtualFiles_Exists(full) ? (int)VirtualFiles_FileSize(full) : -1;
    return f;
}

char *ScriptVM_ReadImport(ScriptVM *vm, const char *name) {
    char full[1024];
    char *text = VirtualFiles_ReadText(full_path(vm, name, full, sizeof full));
    ScriptFile *f = text ? watch(vm, name, false) : NULL;
    if (f) f->imported = true;
    return text;
}

// Runs the file in its language: as an entity script's module, or just runs it. False (reported)
// if it is missing or fails.
static bool run_file(ScriptVM *vm, const char *path, bool module) {
    char full[1024], message[256] = "";
    full_path(vm, path, full, sizeof full);
    int language = language_of(full);
    if (language < 0) {
        const ScriptRuntime *missing = Script_RuntimeOf(full);
        if (missing) snprintf(message, sizeof message, "%.150s: the %s runtime (%s) is not next to the program", ScriptVM_ShownName(vm, path), missing->name, Script_RuntimeFileName(missing));
        else snprintf(message, sizeof message, "%.180s: no script language here runs %.20s files", ScriptVM_ShownName(vm, path), GetFileExtension(full) ? GetFileExtension(full) : "such");
        Script_ReportError(vm, message);
        return false;
    }
    const ScriptRuntime *runtime = Script_RuntimeOf(full);
    if (runtime && runtime->native) {                         // compiled: there is no text to read
        void *native = state_of(vm, language);
        const char *file = ScriptVM_ShownName(vm, path);
        return native && (module ? languages[language]->load_module(native, path, "", file) : languages[language]->run(native, "", file));
    }
    bool graph = IsFileExtension(full, GRAPH_EXT);            // a visual script: compiled to Lua here
    char *text = !VirtualFiles_Exists(full) ? NULL : graph ? Graph_CompileFile(full, message, sizeof message)
                                                  : VirtualFiles_ReadText(full);       // from the .pak in an exported game
    if (!text) {
        char why[256];
        snprintf(why, sizeof why, "%.100s: %.140s", ScriptVM_ShownName(vm, path), message[0] ? message : "could not read the file");
        Script_ReportError(vm, why);
        return false;
    }
    void *state = state_of(vm, language);
    const char *name = ScriptVM_ShownName(vm, path);                  // errors name the file, not its GUID
    bool ok = state && (module ? languages[language]->load_module(state, path, text, name)
                               : languages[language]->run(state, text, name));
    if (graph) free(text); else VirtualFiles_Free(text);
    return ok;
}

bool ScriptVM_RunFile(ScriptVM *vm, const char *path) {
    ScriptFile *f = watch(vm, path, false);
    if (f) f->run = true;
    return run_file(vm, path, false);
}

bool Script_CheckSyntax(const char *code, const char *chunk_name, char *err, size_t size) {
    char none[8];
    if (!err || !size) { err = none; size = sizeof none; }
    err[0] = 0;
    const char *name = chunk_name && chunk_name[0] ? chunk_name : "string";
    const ScriptLanguage *language = Script_LanguageOf(name);
    const ScriptRuntime *missing = language ? NULL : Script_RuntimeOf(name);
    if (missing) { snprintf(err, size, "%s: the %s runtime (%s) is not installed", name, missing->name, Script_RuntimeFileName(missing)); return false; }
    return (language ? language : &script_lua)->check_syntax(code, name, err, size);
}

// ---------- Entity scripts ----------

static int find_instance(const ScriptVM *vm, Entity entity) {
    for (int i = 0; i < vm->run_count; i++) if (vm->run[i].e == entity) return i;
    return -1;
}

int ScriptVM_FindRunning(const ScriptVM *vm, Entity entity) {
    int i = find_instance(vm, entity);
    return i >= 0 && !vm->run[i].failed && !vm->run[i].parked && vm->run[i].object ? i : -1;
}

// Stops the script until its file is reloaded
static void fail(ScriptVM *vm, int index) {
    vm->run[index].failed = true;
    snprintf(vm->run[index].error, sizeof vm->run[index].error, "%s", vm->last_error);
}

ScriptCallResult ScriptVM_CallInstance(ScriptVM *vm, int index, const char *function, const ScriptValue *args, int arg_count) {
    const ScriptInstance *in = &vm->run[index];
    if (in->failed || in->parked || !in->object) return SCRIPT_CALL_MISSING;
    Entity before = vm->current;
    vm->current = in->e;
    ScriptCallResult r = languages[in->language]->call(vm->states[in->language], in->object, function, args, arg_count);
    vm->current = before;
    if (r == SCRIPT_CALL_FAILED) fail(vm, index);
    return r;
}

bool ScriptVM_CallMethod(ScriptVM *vm, Entity entity, const char *method, Entity arg) {
    int index = ScriptVM_FindRunning(vm, entity);
    ScriptValue v = { .kind = SCRIPT_ENTITY, .as.entity = arg };
    return index >= 0 && ScriptVM_CallInstance(vm, index, method, &v, 1) == SCRIPT_CALL_OK;
}

static void start_instance(ScriptVM *vm, int index) {
    ScriptInstance *in = &vm->run[index];
    in->started = true;
    const ScriptFile *f = watched(vm, in->path);
    if (!f || !f->loaded) {
        ScriptFile *added = watch(vm, in->path, true);
        bool ok = added && run_file(vm, in->path, true);
        if (!ok) { fail(vm, index); return; }
        watched(vm, in->path)->loaded = true;                 // (looked up again: the script may have run others)
    }
    char full[1024];
    in->language = language_of(full_path(vm, in->path, full, sizeof full));
    Entity before = vm->current;
    vm->current = in->e;                                      // (a constructor may add handlers)
    int object = languages[in->language]->new_instance(vm->states[in->language], in->path, in->e);
    vm->current = before;
    vm->run[index].object = object;
    if (!object) { fail(vm, index); return; }
    ScriptVM_CallInstance(vm, index, "start", NULL, 0);
}

void ScriptVM_RestartInstance(ScriptVM *vm, int index) {
    ScriptInstance *in = &vm->run[index];
    in->failed = false;
    in->error[0] = 0;
    in->object = 0;
    start_instance(vm, index);
}

static void remove_instance(ScriptVM *vm, int index) {
    ScriptVM_CallInstance(vm, index, "stop", NULL, 0);
    const ScriptInstance *in = &vm->run[index];
    if (in->object) languages[in->language]->free_instance(vm->states[in->language], in->object);
    vm->run[index] = vm->run[--vm->run_count];
}

static bool still_wanted(ScriptVM *vm, const ScriptInstance *in) {
    if (!World_IsAlive(vm->w, in->e)) return false;
    const CScript *s = World_GetRaw(vm->w, in->e, vm->script_id);
    return s && s->enabled && strcmp(s->path, in->path) == 0;
}

void ScriptVM_Update(ScriptVM *vm, float dt) {
    lua_settop(vm->L, 0);
    // Stop the ones no longer wanted
    for (int i = vm->run_count - 1; i >= 0; i--) {
        if (vm->run[i].parked && World_IsParked(vm->w, vm->run[i].e)) continue;
        vm->run[i].parked = false;                            // (the level was forgotten: they are stopped now)
        if (!still_wanted(vm, &vm->run[i])) remove_instance(vm, i);
    }

    // New ones (listed first: a script may add or remove Script components while it starts)
    int before = vm->run_count;
    ComponentId ids[1] = { vm->script_id };
    for (Query q = World_Query(vm->w, ids, 1); Query_Next(&q);) {
        const CScript *s = q.data[0];
        if (!s->enabled || !s->path[0] || find_instance(vm, q.entity) >= 0) continue;
        if (vm->run_count == vm->run_cap) {
            int cap = vm->run_cap ? vm->run_cap * 2 : 32;
            ScriptInstance *n = realloc(vm->run, (size_t)cap * sizeof *n);
            if (!n) break;
            vm->run = n;
            vm->run_cap = cap;
        }
        ScriptInstance *in = &vm->run[vm->run_count++];
        memset(in, 0, sizeof *in);
        in->e = q.entity;
        snprintf(in->path, sizeof in->path, "%s", s->path);
    }
    int total = vm->run_count;
    for (int i = before; i < total; i++)
        if (still_wanted(vm, &vm->run[i])) start_instance(vm, i);

    // Update every running one that is still wanted (an earlier script may have removed it)
    ScriptValue seconds = { .kind = SCRIPT_NUMBER, .as.number = dt };
    for (int i = 0; i < total; i++)
        if (vm->run[i].started && still_wanted(vm, &vm->run[i])) ScriptVM_CallInstance(vm, i, "update", &seconds, 1);
}

// ---------- Parked levels ----------

void ScriptVM_Parked(ScriptVM *vm) {
    for (int i = 0; i < vm->run_count; i++) if (World_IsParked(vm->w, vm->run[i].e)) vm->run[i].parked = true;
}

void ScriptVM_Resumed(ScriptVM *vm) {
    int count = vm->run_count;                                // (only an update changes the list, and this is not inside one)
    int *back = malloc(sizeof *back * (size_t)(count ? count : 1));
    int n = 0;
    for (int i = 0; i < count; i++)                           // all of them first: one may call another
        if (vm->run[i].parked && World_IsAlive(vm->w, vm->run[i].e)) {
            vm->run[i].parked = false;
            if (back) back[n++] = i;
        }
    for (int k = 0; k < n; k++) {
        ScriptInstance *in = &vm->run[back[k]];
        if (in->reloaded) {                                   // what reload_module or a build left to do
            in->reloaded = false;
            if (!in->object) start_instance(vm, back[k]);
            else if (languages[in->language]->poll) ScriptNative_Again(vm->states[in->language], in->object);
            else ScriptVM_CallInstance(vm, back[k], "reload", NULL, 0);
        }
        ScriptVM_CallInstance(vm, back[k], "on_resumed", NULL, 0);
    }
    free(back);
}

void ScriptVM_StopAll(ScriptVM *vm) {
    for (int i = 0; i < vm->run_count; i++) vm->run[i].parked = false;
    while (vm->run_count > 0) remove_instance(vm, vm->run_count - 1);
}

const char *ScriptVM_EntityError(const ScriptVM *vm, Entity entity) {
    int i = find_instance(vm, entity);
    return i >= 0 && vm->run[i].failed ? vm->run[i].error : NULL;
}

// ---------- Hot reload ----------

static bool reload_module(ScriptVM *vm, const char *path) {
    watch(vm, path, true);
    if (!run_file(vm, path, true)) return false;              // the old code stays
    watched(vm, path)->loaded = true;
    Log_Info("Script: reloaded %s", ScriptVM_ShownName(vm, path));
    for (int i = 0; i < vm->run_count; i++) {
        ScriptInstance *in = &vm->run[i];
        if (strcmp(in->path, path) != 0) continue;
        in->failed = false;
        in->error[0] = 0;
        if (in->parked) in->reloaded = true;                  // told when its level is resumed
        else if (!in->object) start_instance(vm, i);          // its first load had failed
        else ScriptVM_CallInstance(vm, i, "reload", NULL, 0);
    }
    return true;
}

// Reloads the entity scripts that import a file that changed, or import one that does
static bool reload_importers(ScriptVM *vm, const char *path) {
    enum { MAX = 256 };
    char (*list)[128] = malloc(MAX * sizeof *list);
    int language = language_of(path);
    bool ok = list != NULL;
    if (list && language >= 0 && vm->states[language] && languages[language]->affected) {
        int n = languages[language]->affected(vm->states[language], ScriptVM_ShownName(vm, path), list, MAX);
        for (int i = 0; i < n; i++) if (strcmp(list[i], path) != 0) ok = reload_module(vm, list[i]) && ok;
    }
    free(list);
    return ok;
}

bool ScriptVM_ReloadFile(ScriptVM *vm, const char *path) {
    lua_settop(vm->L, 0);
    const ScriptFile *f = watched(vm, path);
    int language = language_of(path);
    if (language >= 0 && languages[language]->poll) {
        if (vm->states[language]) languages[language]->poll(vm->states[language]);
        return true;                                          // what changes these scripts is a build
    }
    if (!f) {
        char message[256];
        snprintf(message, sizeof message, "%.200s was never run", ScriptVM_ShownName(vm, path));
        Script_ReportError(vm, message);
        return false;
    }
    bool module = f->module, run = f->run, imported = f->imported;
    watch(vm, path, module);                                  // as it is now
    bool ok = true;
    if (module) ok = reload_module(vm, path);
    else if (run) {
        ok = ScriptVM_RunFile(vm, path);
        if (ok) Log_Info("Script: reloaded %s", ScriptVM_ShownName(vm, path));
    }
    return imported ? reload_importers(vm, path) && ok : ok;
}

void ScriptVM_MarkChanged(ScriptVM *vm, const char *path) {
    ScriptFile *f = vm && path ? watched(vm, path) : NULL;
    if (f) f->mtime = -1;
}

int ScriptVM_ReloadChanged(ScriptVM *vm) {
    int n = 0;
    lua_settop(vm->L, 0);
    for (int i = 0; i < language_count; i++) if (vm->states[i] && languages[i]->poll && languages[i]->poll(vm->states[i])) n++;
    for (int i = 0; i < vm->file_count; i++) {
        char full[1024];
        full_path(vm, vm->files[i].path, full, sizeof full);
        const ScriptRuntime *runtime = Script_RuntimeOf(full);
        if ((runtime && runtime->native) || !VirtualFiles_Exists(full)) continue;
        long t = VirtualFiles_ModTime(full);
        int size = (int)VirtualFiles_FileSize(full);
        if (t == vm->files[i].mtime && size == vm->files[i].size) continue;
        char path[128];
        snprintf(path, sizeof path, "%s", vm->files[i].path);     // the list may grow
        if (ScriptVM_ReloadFile(vm, path)) n++;
        else { ScriptFile *f = watched(vm, path); if (f) { f->mtime = t; f->size = size; } }
    }
    return n;
}

// ---------- The engine functions, as data ----------

int Script_FunctionCount(void) { return script_binding_count; }
const ScriptFunction *Script_FunctionAt(int i) { return i >= 0 && i < script_binding_count ? &script_functions[i] : NULL; }
