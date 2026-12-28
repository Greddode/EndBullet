// Scripts in compiled languages (C++, Rust). A build makes all of a project's scripts in one language into a
// library, ebnative_<id>, which exports the table of languages/eb_native.h. This is the ScriptLanguage that
// runs such a library: the same code for each of these languages.
//
// While a game is being made the library is loaded from a copy, so that a build can write a new one. When there
// is one (poll), every script saves the fields it keeps, the old library goes, and the objects are made
// anew from the new one, with the kept fields as they were.
#include "engine/bytes.h"
#include "engine/script_language.h"
#include "engine/log.h"
#include "engine/pack.h"
#include "engine/savefile.h"
#include "scripting/script_vm.h"
#include "../../languages/eb_native.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The two descriptions are the same ----------

#define SAME(theirs, ours, a, b) _Static_assert(offsetof(theirs, a) == offsetof(ours, b), "eb_native.h: " #a)
_Static_assert(sizeof(EbValue) == sizeof(ScriptValue) && sizeof(EbKind) == sizeof(ScriptValueKind), "eb_native.h: EbValue");
SAME(EbValue, ScriptValue, as, as);
SAME(EbValue, ScriptValue, as.callback.state, as.callback.state);
SAME(EbValue, ScriptValue, length, length);
_Static_assert((int)EB_NIL == (int)SCRIPT_NIL && (int)EB_ENTITY == (int)SCRIPT_ENTITY && (int)EB_OBJECT == (int)SCRIPT_OBJECT && (int)EB_CALLBACK == (int)SCRIPT_CALLBACK, "eb_native.h: EbKind");
_Static_assert((int)EB_CALL_MISSING == (int)SCRIPT_CALL_MISSING && (int)EB_CALL_FAILED == (int)SCRIPT_CALL_FAILED, "eb_native.h: results");
_Static_assert(sizeof(EbHost) == sizeof(ScriptHost), "eb_native.h: EbHost");
SAME(EbHost, ScriptHost, report_error, report_error);
SAME(EbHost, ScriptHost, set_error, set_error);
SAME(EbHost, ScriptHost, keep, keep);
SAME(EbHost, ScriptHost, call, call);
SAME(EbHost, ScriptHost, next, next);
SAME(EbHost, ScriptHost, add_component, add_component);
SAME(EbHost, ScriptHost, views, view);
SAME(EbHost, ScriptHost, entities, entities);
SAME(EbHost, ScriptHost, component, component);

// ---------- State ----------

typedef struct { char path[128], file[128]; } Module;         // as the VM calls it, and its file in the project

typedef struct Kept { struct Kept *next; char *name; size_t size; char bytes[]; } Kept;

typedef struct {
    const EbScript *script;
    void           *self;                                     // NULL: free, or it could not be made
    Entity          entity;
    char            file[128];
    bool            used;
    Kept           *kept;                                     // while the library changes
} Instance;

typedef struct Held { struct Held *next, **at; void *held; char file[128]; } Held;

typedef struct {
    ScriptVM            *vm;
    const ScriptRuntime *runtime;
    void                *library;
    const EbModule      *module;                              // NULL: nothing is loaded
    char                 copy[1200];
    int64_t              mtime;                               // of the library that was tried last
    int                  size;
    Module              *modules;
    int                  module_count;
    Instance            *instances;
    int                  instance_count;
    Held                *held;
    const char          *running;                             // the file whose code runs: functions it gives are its own
} Native;

static void report(Native *n, const char *file, const char *function, const char *message) {
    char text[1400];
    // One that says its place, as Rust's do, needs only the function
    size_t length = strlen(file);
    if (strncmp(message, file, length) == 0 && message[length] == ':' && message[length + 1] >= '0' && message[length + 1] <= '9') {
        const char *rest = strstr(message + length + 1, ": ");
        if (rest) {
            snprintf(text, sizeof text, "%.*s: %s%s%s", (int)(rest - message), message, function ? function : "", function ? ": " : "", rest + 2);
            Script_ReportError(n->vm, text);
            return;
        }
    }
    snprintf(text, sizeof text, "%s: %s%s%s", file, function ? function : "", function ? ": " : "", message);
    Script_ReportError(n->vm, text);
}

static const char *host_error(Native *n) { return Script_Host()->error(n->vm); }

// ---------- The library ----------

static int file_size(const char *path) { return FileExists(path) ? GetFileLength(path) : -1; }

static void unload(Native *n) {
    if (!n->library) return;
    for (Held *h = n->held; h; h = h->next) if (h->held) { n->module->release(h->held); h->held = NULL; }
    ScriptHost_ForgetCallbacks(n->vm, n);
    if (n->module) n->module->detach((EbVM *)n->vm);
    n->module = NULL;
    ScriptRuntime_CloseLibrary(n->library);
    n->library = NULL;
    if (n->copy[0]) remove(n->copy);
    n->copy[0] = 0;
}

// Copies the library, for a build to be able to replace it. The copies of a game that crashed go here too.
static bool copy_library(Native *n, const char *from) {
    static int serial;
    char folder[1100];
    snprintf(folder, sizeof folder, "%s/live", GetDirectoryPath(from));
    SaveFile_MakeFolder(folder);
    if (!serial) {
        FilePathList old = LoadDirectoryFiles(folder);
        for (unsigned i = 0; i < old.count; i++) if (GetFileModTime(old.paths[i]) + 24 * 3600 < GetFileModTime(from)) remove(old.paths[i]);
        UnloadDirectoryFiles(old);
    }
    int size = 0;
    unsigned char *bytes = LoadFileData(from, &size);
    if (!bytes) return false;
    do snprintf(n->copy, sizeof n->copy, "%s/%d-%s", folder, ++serial + GetRandomValue(1, 1000000) * 100, GetFileName(from)); while (FileExists(n->copy));
    bool ok = SaveFileData(n->copy, bytes, size);
    UnloadFileData(bytes);
    if (!ok) { Log_Error("Script: could not copy %s to %s", from, n->copy); n->copy[0] = 0; }
    return ok;
}

// The library as it is on disk now. False if there is none or it does not work (reported).
static bool load(Native *n, const char *path) {
    bool shipped = Pack_MountedCount() > 0;
    n->mtime = ScriptRuntime_FileTime(path);
    n->size = file_size(path);
    if (!shipped && !copy_library(n, path)) return false;
    n->library = ScriptRuntime_OpenLibrary(shipped ? path : n->copy);
    if (!n->library) return false;
    EbNativeOpenFn open;
    void *symbol = ScriptRuntime_Symbol(n->library, EB_NATIVE_OPEN);
    memcpy(&open, &symbol, sizeof open);
    const EbModule *module = open ? open((const EbHost *)Script_Host()) : NULL;
    if (!module || module->version != EB_NATIVE_VERSION) {
        Log_Error("Script: %s was built for another version of the engine: build the %s scripts again", path, n->runtime->name);
        unload(n);
        return false;
    }
    n->module = module;
    module->attach((EbVM *)n->vm, n);
    return true;
}

static const char *library_path(const Native *n) {
    return Pack_MountedCount() ? Script_RuntimeLibrary(n->runtime) : Script_NativeLibrary(n->runtime, n->vm->base);
}

static const EbScript *find_script(const Native *n, const char *file) {
    for (int i = 0; n->module && i < n->module->script_count(); i++) {
        const EbScript *s = n->module->script(i);
        if (strcmp(s->file, file) == 0) return s;
    }
    return NULL;
}

// ---------- The language ----------

static void *create(ScriptVM *vm, const char *id) {
    Native *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    n->vm = vm;
    for (int i = 0; i < Script_RuntimeCount(); i++) if (strcmp(Script_RuntimeAt(i)->id, id) == 0) n->runtime = Script_RuntimeAt(i);
    return n;
}

static void destroy(void *state) {
    Native *n = state;
    for (int i = 0; i < n->instance_count; i++) if (n->instances[i].self) n->instances[i].script->destroy(n->instances[i].self);
    unload(n);
    while (n->held) { Held *h = n->held; n->held = h->next; free(h); }
    free(n->modules);
    free(n->instances);
    free(n);
}

static bool run(void *state, const char *code, const char *name) {
    (void)code;
    report(state, name, NULL, "a compiled script is put on an entity; it cannot be run by itself");
    return false;
}

static bool load_module(void *state, const char *path, const char *code, const char *name) {
    (void)code;
    Native *n = state;
    if (!n->module) {
        char file[1200], message[400];
        snprintf(file, sizeof file, "%s", library_path(n));
        if (!file[0] || !FileExists(file)) {
            snprintf(message, sizeof message, "the %s scripts are not built yet (there is no %s)", n->runtime->name, Script_RuntimeFileName(n->runtime));
            report(n, name, NULL, message);
            return false;
        }
        if (!load(n, file)) { report(n, name, NULL, "the library with the scripts could not be loaded"); return false; }
    }
    if (!find_script(n, name)) {
        report(n, name, NULL, strcmp(n->runtime->id, "cpp") == 0 ? "there is no script in it (EB_ENTITY_SCRIPT), or it was not built since"
                                                                 : "there is no script in it (entity_script!), or it was not built since");
        return false;
    }
    int i = 0;
    while (i < n->module_count && strcmp(n->modules[i].path, path) != 0) i++;
    if (i == n->module_count) {
        Module *more = realloc(n->modules, (size_t)(i + 1) * sizeof *more);
        if (!more) return false;
        n->modules = more;
        n->module_count++;
    }
    snprintf(n->modules[i].path, sizeof n->modules[i].path, "%s", path);
    snprintf(n->modules[i].file, sizeof n->modules[i].file, "%s", name);
    return true;
}

static bool make(Native *n, Instance *in) {
    in->script = find_script(n, in->file);
    if (!in->script) { report(n, in->file, NULL, "the script is not in the library any more"); return false; }
    const char *before = n->running;
    char file[128];
    snprintf(file, sizeof file, "%s", in->file);              // (instances may move)
    int index = (int)(in - n->instances);
    n->running = file;
    Script_Host()->set_error(n->vm, "");
    void *self = in->script->create(in->entity);
    n->running = before;
    n->instances[index].self = self;
    if (!self) report(n, file, NULL, host_error(n)[0] ? host_error(n) : "the script could not be made");
    return self != NULL;
}

static int new_instance(void *state, const char *path, Entity entity) {
    Native *n = state;
    int m = 0, i = 0;
    while (m < n->module_count && strcmp(n->modules[m].path, path) != 0) m++;
    if (m == n->module_count) return 0;
    while (i < n->instance_count && n->instances[i].used) i++;
    if (i == n->instance_count) {
        Instance *more = realloc(n->instances, (size_t)(i * 2 + 8) * sizeof *more);
        if (!more) return 0;
        memset(more + i, 0, (size_t)(i + 8) * sizeof *more);
        n->instances = more;
        n->instance_count = i * 2 + 8;
    }
    Instance *in = &n->instances[i];
    *in = (Instance){ .entity = entity, .used = true };
    snprintf(in->file, sizeof in->file, "%s", n->modules[m].file);
    if (make(n, in)) return i + 1;
    n->instances[i].used = false;
    return 0;
}

static void free_instance(void *state, int instance) {
    Native *n = state;
    Instance in = n->instances[instance - 1];
    if (in.self) in.script->destroy(in.self);
    n->instances[instance - 1] = (Instance){ 0 };
}

static ScriptCallResult call(void *state, int instance, const char *function, const ScriptValue *args, int arg_count) {
    Native *n = state;
    Instance in = n->instances[instance - 1];                 // (a script that is started meanwhile may move them)
    if (!in.self) return SCRIPT_CALL_MISSING;
    const char *before = n->running;
    n->running = in.file;
    int result = in.script->call(in.self, function, (const EbValue *)args, arg_count);
    n->running = before;
    if (result == EB_CALL_FAILED) report(n, in.file, function, host_error(n));
    return (ScriptCallResult)result;
}

static bool check_syntax(const char *code, const char *name, char *err, size_t size) {       // the compiler does that
    (void)code; (void)name; (void)err; (void)size;
    return true;
}

static size_t memory_used(void *state) { (void)state; return 0; }

// ---------- Functions the engine holds ----------

static void *hold_function(void *state, void *function) {
    Native *n = state;
    Held *h = n->module ? calloc(1, sizeof *h) : NULL;
    if (!h) return NULL;
    h->held = n->module->hold(function);
    if (!h->held) { free(h); return NULL; }
    snprintf(h->file, sizeof h->file, "%s", n->running ? n->running : n->runtime->name);
    h->at = &n->held;
    h->next = n->held;
    if (h->next) h->next->at = &h->next;
    n->held = h;
    return h;
}

static void drop_function(void *state, void *held) {
    Native *n = state;
    Held *h = held;
    if (h->held) n->module->release(h->held);
    *h->at = h->next;
    if (h->next) h->next->at = h->at;
    free(h);
}

static bool call_function(void *state, void *held, const ScriptValue *args, int arg_count) {
    Native *n = state;
    Held *h = held;
    if (!h->held) return true;                                // of a library that is gone: its script has given it anew
    char file[128], message[1200];
    snprintf(file, sizeof file, "%s", h->file);               // (the call may drop it)
    const char *before = n->running;
    n->running = file;
    bool ok = n->module->call_held(h->held, (const EbValue *)args, arg_count);
    n->running = before;
    if (ok) return true;
    snprintf(message, sizeof message, "%s", host_error(n));
    if (strncmp(message, "assets/", 7) != 0) {                // not said yet by one that it called
        char with_file[1400];
        snprintf(with_file, sizeof with_file, "%s: %s", file, message);
        Script_Host()->set_error(n->vm, with_file);
    }
    return false;
}

// ---------- A new library ----------

static void save_field(void *context, const char *name, const void *bytes, size_t size) {
    Instance *in = context;
    size_t length = strlen(name) + 1;
    Kept *k = malloc(sizeof *k + size + length);
    if (!k) return;
    k->size = size;
    if (size) memcpy(k->bytes, bytes, size);
    k->name = k->bytes + size;
    memcpy(k->name, name, length);
    k->next = in->kept;
    in->kept = k;
}

static const void *load_field(void *context, const char *name, size_t *size) {
    for (const Kept *k = ((Instance *)context)->kept; k; k = k->next)
        if (strcmp(k->name, name) == 0) { *size = k->size; return k->bytes; }
    return NULL;
}

static void keep(Instance *in, bool saving) {
    const EbState state = { in, save_field, load_field };
    in->script->state(in->self, &state, saving);
}

// The script on that instance, as the VM knows it
static int running_index(const Native *n, int instance) {
    for (int i = 0; i < n->vm->run_count; i++) {
        const ScriptInstance *r = &n->vm->run[i];
        if (r->object == instance + 1 && n->vm->states[r->language] == n) return i;
    }
    return -1;
}

static void forget_kept(Instance *in) { while (in->kept) { Kept *k = in->kept; in->kept = k->next; free(k); } }

// Without a reload() that sets up what the library had given to the engine (its functions), start() does it.
// The object's fields are those it kept (Instance.kept), before and after.
static void go_on(Native *n, int i, int index) {
    if (ScriptVM_CallInstance(n->vm, index, "reload", NULL, 0) != SCRIPT_CALL_MISSING) return;
    ScriptVM_CallInstance(n->vm, index, "start", NULL, 0);
    if (n->instances[i].self) keep(&n->instances[i], false);
}

void ScriptNative_Again(void *state, int instance) {
    Native *n = state;
    int i = instance - 1, index = running_index(n, i);
    if (index < 0 || !n->instances[i].self) return;
    keep(&n->instances[i], true);
    go_on(n, i, index);
    forget_kept(&n->instances[i]);
}

static bool poll(void *state) {
    Native *n = state;
    if (Pack_MountedCount() || n->running) return false;      // not from inside one of its scripts
    char path[1200];
    snprintf(path, sizeof path, "%s", library_path(n));
    if (!FileExists(path) || (ScriptRuntime_FileTime(path) == n->mtime && file_size(path) == n->size)) return false;

    for (int i = 0; i < n->instance_count; i++) {
        Instance *in = &n->instances[i];
        if (!in->self) continue;
        keep(in, true);
        in->script->destroy(in->self);
        in->self = NULL;
    }
    unload(n);
    bool loaded = load(n, path);
    if (loaded) Log_Info("Script: the %s scripts were built again and are in use", n->runtime->name);

    // Those that ran: a new object with the old one's kept fields
    for (int i = 0; i < n->instance_count; i++) {
        if (!n->instances[i].used) continue;
        int index = running_index(n, i);
        if (index < 0) continue;
        ScriptInstance *r = &n->vm->run[index];
        r->failed = false;
        r->error[0] = 0;
        if (!loaded || !make(n, &n->instances[i])) {
            r->failed = true;
            snprintf(r->error, sizeof r->error, "%s", loaded ? n->vm->last_error : "the library with the scripts could not be loaded");
            continue;
        }
        keep(&n->instances[i], false);
        if (r->parked) r->reloaded = true;                    // it goes on when its level is resumed
        else go_on(n, i, index);
    }
    for (int i = 0; i < n->instance_count; i++) forget_kept(&n->instances[i]);

    // Those that could not start before
    for (int i = 0; loaded && i < n->vm->run_count; i++) {
        ScriptInstance *r = &n->vm->run[i];
        const ScriptRuntime *runtime = r->failed && !r->object ? Script_RuntimeOf(ScriptVM_ShownName(n->vm, r->path)) : NULL;
        if (runtime != n->runtime || !runtime) continue;
        if (r->parked) { r->failed = false; r->reloaded = true; }
        else ScriptVM_RestartInstance(n->vm, i);
    }
    return true;
}

// ---------- Saved games ----------
//
// The fields a script keeps when it is built again (EB_KEEP, keep!), for each: its entity, how many, then name, size and bytes.

static void write_u32(ScriptWriteFn write, void *context, uint32_t v) {
    const uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    write(context, b, 4);
}

static bool save(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context) {
    Native *n = state;
    write_u32(write, context, (uint32_t)count);
    for (int i = 0; i < count; i++) {
        Instance *in = &n->instances[instances[i] - 1];
        if (in->self) keep(in, true);
        uint32_t fields = 0;
        for (const Kept *k = in->kept; k; k = k->next) fields++;
        write_u32(write, context, entities[i]);
        write_u32(write, context, fields);
        for (const Kept *k = in->kept; k; k = k->next) {
            write_u32(write, context, (uint32_t)strlen(k->name) + 1);
            write(context, k->name, strlen(k->name) + 1);
            write_u32(write, context, (uint32_t)k->size);
            write(context, k->bytes, k->size);
        }
        forget_kept(in);
    }
    return true;
}

static bool restore(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size) {
    Native *n = state;
    ByteReader r = Bytes_Reader(bytes, (int)size);
    for (uint32_t left = Bytes_U32(&r); left && r.ok; left--) {
        Entity entity = Bytes_U32(&r);
        Instance *in = NULL;
        for (int i = 0; i < count; i++) if (entities[i] == entity) in = &n->instances[instances[i] - 1];
        for (uint32_t fields = Bytes_U32(&r); fields && r.ok; fields--) {
            const uint8_t *part[2];
            uint32_t length[2];
            for (int k = 0; k < 2; k++) {
                length[k] = Bytes_U32(&r);
                if (!r.ok || length[k] > (uint32_t)(r.len - r.pos) || (k == 0 && (!length[0] || r.buf[r.pos + (int)length[0] - 1]))) return false;
                part[k] = r.buf + r.pos;
                r.pos += (int)length[k];
            }
            if (in) save_field(in, (const char *)part[0], part[1], length[1]);
        }
        if (in && in->self) keep(in, false);
        if (in) forget_kept(in);
    }
    return r.ok;
}

// ---------- One table for each language ----------

static void *create_cpp(ScriptVM *vm, const ScriptVMOptions *limits) { (void)limits; return create(vm, "cpp"); }
static void *create_rust(ScriptVM *vm, const ScriptVMOptions *limits) { (void)limits; return create(vm, "rust"); }

#define NATIVE(name_, extensions_, create_) {                                                                     \
    .version = SCRIPT_LANGUAGE_VERSION, .name = name_, .extensions = extensions_, .create = create_, .destroy = destroy, .run = run, \
    .load_module = load_module, .new_instance = new_instance, .free_instance = free_instance, .call = call,       \
    .check_syntax = check_syntax, .memory_used = memory_used, .hold_function = hold_function,                     \
    .drop_function = drop_function, .call_function = call_function, .poll = poll,          \
    .save = save, .load = restore }

const ScriptLanguage *ScriptNative_Language(const char *id) {
    static const ScriptLanguage cpp = NATIVE("C++", ".cpp;.cc;.cxx", create_cpp);
    static const ScriptLanguage rust = NATIVE("Rust", ".rs", create_rust);
    return strcmp(id, "cpp") == 0 ? &cpp : strcmp(id, "rust") == 0 ? &rust : NULL;
}
