// The Python language (ScriptLanguage, engine/script_language.h): its state and limits, the scripts of
// entities, functions the engine keeps, and errors.
#include "py.h"
#include "pocketpy/interpreter/heap.h"
#include "pocketpy/objects/exception.h"
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const ScriptHost *H;

enum { INTERPRETERS = 16 };                  // pocketpy's; number 0 only checks syntax
static Py *states[INTERPRETERS];

bool Py_Grow(void **list, int count, int *cap, int first, size_t size) {
    if (count < *cap) return true;
    int n = *cap ? *cap * 2 : first;
    void *more = realloc(*list, (size_t)n * size);
    if (!more) return false;
    *list = more;
    *cap = n;
    return true;
}

// ---------- Memory ----------

// All interpreters share the allocator, so every block says whose it is
typedef union { struct { size_t size; int owner; } block; long double align; char room[16]; } Header;

static void *no_memory(void) {
    Py *py = pk_current_vm ? states[VM__index(pk_current_vm)] : NULL;
    if (py && py->entry) longjmp(py->entry->jump, 1);         // pocketpy cannot go on without it
    return NULL;
}

// Small blocks are always given: when they add up to too much, the script is stopped at its next
// instruction (on_budget). One that is far too big is not even asked for.
static bool fits(const Py *py, size_t size) {
    size_t limit = py ? py->limits.memory_limit : 0;
    return !limit || size < 65536 || (size < limit && py->memory + size < limit + limit / 4);
}

static void count_memory(Py *py, size_t more, size_t less) {
    if (!py) return;
    py->memory += more;
    py->memory -= less;
    if (!py->limits.memory_limit || py->memory <= py->limits.memory_limit || py->full || more <= less) return;
    if (!pk_current_vm || states[VM__index(pk_current_vm)] != py) return;
    py->full = true;
    py->saved_budget = py_getbudget();
    py_setbudget(0);
}

static void *py_allocate(size_t size) {
    int owner = pk_current_vm ? VM__index(pk_current_vm) : 0;
    Py *py = owner >= 0 ? states[owner] : NULL;
    Header *h = fits(py, size) && size < SIZE_MAX / 2 ? malloc(sizeof *h + size) : NULL;
    if (!h) return no_memory();
    h->block.size = size;
    h->block.owner = owner;
    count_memory(py, size, 0);
    return h + 1;
}

static void py_release(void *p) {
    if (!p) return;
    Header *h = (Header *)p - 1;
    if (h->block.owner >= 0) count_memory(states[h->block.owner], 0, h->block.size);
    free(h);
}

static void *py_reallocate(void *p, size_t size) {
    if (!p) return py_allocate(size);
    Header *h = (Header *)p - 1;
    size_t before = h->block.size;
    Py *py = h->block.owner >= 0 ? states[h->block.owner] : NULL;
    if ((size > before && !fits(py, size - before)) || size > SIZE_MAX / 2) return no_memory();
    h = realloc(h, sizeof *h + size);
    if (!h) return no_memory();
    h->block.size = size;
    count_memory(py, size, before);
    return h + 1;
}

// ---------- Limits ----------

static void refill(Py *py) {
    int n = !py->limits.instruction_limit || py->left > INT_MAX ? INT_MAX : (int)py->left;
    if (py->limits.instruction_limit) py->left -= (uint64_t)n;
    py_setbudget(n);
}

// The count of instructions is used up, or the memory. Once it is, this is called for every one there is
// after it, so that a script that catches the error does not go on.
static bool on_budget(void) {
    Py *py = py_of();
    if (!py || py->quiet) { py_setbudget(100000); return true; }
    if (py->full) {
        py->full = false;
        py_gc_collect();
        if (py->memory <= py->limits.memory_limit) { py_setbudget(py->saved_budget > 0 ? py->saved_budget : 0); return true; }
        py->full = true;
        py_setbudget(0);
        return py_exception(py->memory_error, "not enough memory");
    }
    if (!py->limits.instruction_limit || py->left) { refill(py); return true; }
    py_setbudget(0);
    return Py_Throw(py, "instruction limit reached (endless loop?)");
}

// ---------- Errors ----------

bool Py_ThrowHostError(Py *py) { return Py_Throw(py, "%s", H->error(py->vm)); }

bool Py_Throw(Py *py, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    return py_exception(py->error ? py->error : tp_RuntimeError, "%s", text);
}

static bool has_position(const char *message) {
    const char *p = strchr(message, ':');
    if (!p || p == message || p[1] < '0' || p[1] > '9') return false;
    for (const char *c = message; c < p; c++) if (*c == '\n') return false;
    for (p++; *p >= '0' && *p <= '9';) p++;
    return *p == ':';
}

// The exception that is set as "file:line: message". It is cleared.
static void take_error(Py *py, char *out, size_t size) {
    py_TValue error = pk_current_vm->unhandled_exc;
    if (py_isnil(&error)) { snprintf(out, size, "an unknown error"); return; }
    char place[256] = "";
    const BaseException *e = py_touserdata(&error);
    for (int i = 0; i < e->stacktrace.length && !place[0]; i++) {             // the innermost first
        const BaseExceptionFrame *at = c11__at(BaseExceptionFrame, &e->stacktrace, i);
        const char *file = at->src->filename->data;
        if (at->lineno > 0 && file[0] != '<' && (!py || Py_FindSource(py, file, false) >= 0)) snprintf(place, sizeof place, "%s:%d: ", file, at->lineno);
    }
    if (py) py->quiet = true;
    char *text = safe_stringify_exception(&error);
    if (py) py->quiet = false;
    const char *type = py_tpname(error.type);
    // The engine's own say enough
    bool plain = error.type == tp_Exception || (py && (error.type == py->error || error.type == py->memory_error));
    if (has_position(text)) snprintf(out, size, "%s", text);                  // from another script, through the engine
    else snprintf(out, size, "%s%s%s%s", place, plain ? "" : type, plain ? "" : text[0] ? ": " : "", plain && !text[0] ? type : text);
    py_free(text);
    py_newnil(&pk_current_vm->unhandled_exc);
}

// ---------- Calls from outside ----------

static void recover(Py *py, const Entry *e) {
    VM *vm = pk_current_vm;
    char place[256] = "";
    for (const py_Frame *f = vm->top_frame; f && f != e->frame && !place[0]; f = f->f_back) {
        const char *file = f->co->src->filename->data;
        if (file[0] != '<' && Py_FindSource(py, file, false) >= 0) snprintf(place, sizeof place, "%s:%d: ", file, Frame__lineno(f));
    }
    while (vm->top_frame && vm->top_frame != e->frame) VM__pop_frame(vm);
    vm->stack.sp = e->sp;
    vm->curr_class = vm->curr_function = NULL;
    py_newnil(&vm->unhandled_exc);
    Py_Rollback(py, e->undo);
    py->quiet = false;
    py_exception(py->memory_error ? py->memory_error : tp_RuntimeError, "%snot enough memory", place);
}

static void flush_line(Py *py) {
    if (!py->line_length) return;
    py->line[py->line_length] = 0;
    py->line_length = 0;
    H->log(0, py->line);
}

#ifdef __GNUC__
#define STACK_HERE(local) __builtin_frame_address(0)          // (a local variable can be elsewhere with a sanitizer)
#else
#define STACK_HERE(local) (&(local))
#endif

bool Py_Run(Py *py, bool (*body)(Py *, void *), void *arg, char *err, size_t size) {
    Entry entry;
    int depth = py->load_depth;
    entry.outer = py->entry;
    entry.before = pk_current_vm;
    py_switchvm(py->index);
    VM *vm = pk_current_vm;
    entry.frame = vm->top_frame;
    entry.sp = vm->stack.sp;
    entry.undo = py->undo_count;
    if (!entry.outer) {
        py->left = py->limits.instruction_limit;
        py->full = false;
        refill(py);
        py_setstacklimit((char *)((uintptr_t)STACK_HERE(entry) - 384 * 1024));        // the main thread has 1 MB on Windows
        if (py->limits.memory_limit && py->memory > py->limits.memory_limit) { py->full = true; py->saved_budget = py_getbudget(); py_setbudget(0); }
    }
    py->load_depth = 0;                                       // what a handler loads does not belong to what is being loaded
    py->entry = &entry;
    volatile bool ok = false;
    if (setjmp(entry.jump) == 0) ok = body(py, arg);
    else recover(py, &entry);
    if (!ok) {
        if (setjmp(entry.jump) == 0) {
            if (err) take_error(py, err, size);
        } else if (err) snprintf(err, size, "not enough memory");
        py_newnil(&vm->unhandled_exc);
        while (vm->top_frame && vm->top_frame != entry.frame) VM__pop_frame(vm);
    }
    vm->stack.sp = entry.sp;
    py->load_depth = depth;
    py->entry = entry.outer;
    if (!entry.outer) flush_line(py);
    pk_current_vm = entry.before;
    return ok;
}

// Names the file even if the error does not say where it happened
static void report_in(Py *py, const char *name, const char *message) {
    char whole[1200];
    bool named = has_position(message) || strncmp(message, name, strlen(name)) == 0;
    snprintf(whole, sizeof whole, "%s%s%s", named ? "" : name, named ? "" : ": ", message);
    H->report_error(py->vm, whole);
}

// ---------- Files ----------

typedef struct { const char *code, *name, *path; } File;

static bool run_file(Py *py, void *arg) {
    const File *f = arg;
    int source = Py_FindSource(py, f->name, true);
    return source < 0 ? Py_Throw(py, "%s: too long a path", f->name) : Py_Execute(py, source, f->code);
}

static bool l_run(void *state, const char *code, const char *name) {
    char message[1024];
    bool ok = Py_Run(state, run_file, &(File){ code, name, NULL }, message, sizeof message);
    if (!ok) report_in(state, name, message);
    return ok;
}

// The classes of a file that nothing in it extends
typedef struct { const Py *py; const Source *source; py_TypeInfo *found[16]; int count; const char *plain; int functions; } Classes;

static bool look_at(py_Name name, py_Ref value, void *ctx) {
    Classes *c = ctx;
    if (value->type == tp_function) {
        const Function *f = py_touserdata(value);
        if (!f->cfunc && f->module == c->source->module) c->functions++;
        return true;
    }
    if (value->type != tp_type) return true;
    py_TypeInfo *type = py_touserdata(value);
    if (type->module != c->source->module || type->name != name) return true;             // imported, or a second name
    if (!py_issubclass(type->index, c->py->entity_script)) {
        if (py_getdict(value, py_name("update")) || py_getdict(value, py_name("start"))) c->plain = py_name2str(name);
        return true;
    }
    for (int i = 0; i < c->count; i++) {
        if (py_issubclass(c->found[i]->index, type->index)) return true;
        if (py_issubclass(type->index, c->found[i]->index)) { c->found[i] = type; return true; }
    }
    if (c->count < 16) c->found[c->count++] = type;
    return true;
}

static bool add_function(py_Name name, py_Ref value, void *ctx) {
    const Classes *c = ((void **)ctx)[0];
    if (value->type != tp_function || ((Function *)py_touserdata(value))->module != c->source->module) return true;
    py_setdict(((void **)ctx)[1], name, value);
    return true;
}

// What the instances of a file's script are: its class, or one made of its functions
static bool find_class(Py *py, const Source *s, py_Type *functions, py_TValue *out) {
    Classes c = { .py = py, .source = s };
    py_applydict(s->module, look_at, &c);
    if (c.count > 1) {
        const char *a = py_name2str(c.found[0]->name), *b = py_name2str(c.found[1]->name);
        bool swap = strcmp(a, b) > 0;
        return Py_Throw(py, "%s: has more than one entity script, %s and %s: give each a file of its own", s->name, swap ? b : a, swap ? a : b);
    }
    if (c.count) { *out = c.found[0]->self; return true; }
    if (c.plain) return Py_Throw(py, "%s: an entity script extends EntityScript: write class %s(EntityScript)", s->name, c.plain);
    if (!c.functions) return Py_Throw(py, "%s: an entity script is a class that extends EntityScript, or functions such as update(self, dt)", s->name);
    if (!*functions) *functions = pk_newtype("Script", py->entity_script, s->module, NULL, true, false);
    *out = *py_tpobject(*functions);
    py_cleardict(out);
    py_applydict(s->module, add_function, (void *[]){ &c, out });
    return true;
}

static bool load_file(Py *py, void *arg) {
    const File *f = arg;
    if (!run_file(py, arg)) return false;
    int source = Py_FindSource(py, f->name, false), i = 0;
    while (i < py->module_count && strcmp(py->modules[i].path, f->path) != 0) i++;
    bool known = i < py->module_count;
    py_Type functions = known ? py->modules[i].functions : 0;
    py_TValue type;
    if (!find_class(py, &py->sources[source], &functions, &type)) return false;
    if (!known) {
        if (!GROW(py->modules, py->module_count, py->module_cap, 16)) return Py_Throw(py, "not enough memory");
        memset(&py->modules[i], 0, sizeof *py->modules);
        snprintf(py->modules[i].path, sizeof py->modules[i].path, "%s", f->path);
        py->module_count++;
    }
    Module *m = &py->modules[i];
    m->source = source;
    m->functions = functions;
    m->type = type;
    // The ones that run go on with the new functions and keep what they know. A class with the same name is
    // the same class; for another one they change over.
    for (int k = 0; k < py->instance_count; k++) {
        Instance *in = &py->instances[k];
        if (in->used && in->module == i) in->object.type = in->object._obj->type = py_totype(&type);
    }
    return true;
}

static bool l_load_module(void *state, const char *path, const char *code, const char *name) {
    char message[1024];
    bool ok = Py_Run(state, load_file, &(File){ code, name, path }, message, sizeof message);
    if (!ok) report_in(state, name, message);
    return ok;
}

// ---------- Entities ----------

typedef struct { int module; Entity entity; int instance; } Making;

static bool make_instance(Py *py, void *arg) {
    Making *m = arg;
    py_Type type = py_totype(&py->modules[m->module].type);
    // The entity and the world are there before __init__, which takes nothing
    py_StackRef object = py_pushtmp();
    py_newobject(object, type, -1, 0);
    py_newint(py_emplacedict(object, py_name("entity")), m->entity);
    py_setdict(object, py_name("world"), &py->world);
    py_Ref init = py_tpfindmagic(type, __init__);
    if (init && !py_call(init, 1, object)) return false;
    int i = py->free_from;
    while (i < py->instance_count && py->instances[i].used) i++;
    if (i == py->instance_count) {
        if (!GROW(py->instances, py->instance_count, py->instance_cap, 64)) return Py_Throw(py, "not enough memory");
        py->instance_count++;
    }
    py->instances[i] = (Instance){ *object, m->module, true };
    py->free_from = i + 1;
    m->instance = i + 1;
    return true;
}

static int l_new_instance(void *state, const char *path, Entity entity) {
    Py *py = state;
    char message[1024];
    Making m = { .entity = entity };
    while (m.module < py->module_count && strcmp(py->modules[m.module].path, path) != 0) m.module++;
    if (m.module == py->module_count) return 0;
    if (!Py_Run(py, make_instance, &m, message, sizeof message)) report_in(py, py->sources[py->modules[m.module].source].name, message);
    return m.instance;
}

static void l_free_instance(void *state, int instance) {
    Py *py = state;
    py->instances[instance - 1].used = false;
    if (instance - 1 < py->free_from) py->free_from = instance - 1;
}

typedef struct { py_TValue function, self; const ScriptValue *args; int arg_count; bool missing; const char *name; bool give; } Call;

// function(self?, args...)
static bool run_call(Py *py, void *arg) {
    Call *c = arg;
    if (c->name) {
        py_Name name = py_name(c->name);
        py_Ref f = py_tpfindname(c->self.type, name);
        if (f && f->type != tp_function) f = NULL;
        c->missing = !f;
        if (!f && (f = py_getdict(&c->self, name)) && py_callable(f)) {        // one of its own, set on self
            c->missing = false;
            c->function = *f;
            py_push(f);
            py_pushnil();
        } else if (f && !c->missing) {
            py_push(f);
            py_push(&c->self);
        } else { c->missing = true; return true; }
    } else {
        py_push(&c->function);
        py_pushnil();
    }
    for (int i = 0; i < c->arg_count; i++) {
        py_TValue value;
        if (!Py_FromHost(py, &c->args[i], false, &value)) return false;
        py_push(&value);
    }
    if (!py_vectorcall((uint16_t)c->arg_count, 0)) return false;
    if (!c->give || py_isnone(py_retval())) return true;
    py_push(py_retval());
    Row row;
    Row_Begin(&row);
    bool ok = Row_Add(&row, py_peek(-1));
    if (ok && !H->give(py->vm, row.values, row.count)) ok = Py_ThrowHostError(py);
    Row_End(&row);
    return ok;
}

static ScriptCallResult l_call(void *state, int instance, const char *function, const ScriptValue *args, int arg_count) {
    Py *py = state;
    char message[1024];
    const Instance *in = &py->instances[instance - 1];
    int module = in->module;
    Call c = { .self = in->object, .args = args, .arg_count = arg_count, .name = function };
    if (Py_Run(py, run_call, &c, message, sizeof message)) return c.missing ? SCRIPT_CALL_MISSING : SCRIPT_CALL_OK;
    report_in(py, py->sources[py->modules[module].source].name, message);
    return SCRIPT_CALL_FAILED;
}

// ---------- Functions the engine keeps ----------

static void *l_hold(void *state, void *function) {
    Py *py = state;
    Held *h = malloc(sizeof *h);
    if (!h) return NULL;
    PyObject *object = function;
    memset(&h->function, 0, sizeof h->function);
    h->function.type = object->type;
    h->function.is_ptr = true;
    h->function._obj = object;
    h->next = py->held.next;
    h->prev = &py->held;
    h->next->prev = py->held.next = h;
    return h;
}

static void l_drop(void *state, void *held) {
    (void)state;
    Held *h = held;
    h->prev->next = h->next;
    h->next->prev = h->prev;
    free(h);
}

static bool l_call_function(void *state, void *held, const ScriptValue *args, int arg_count) {
    Py *py = state;
    char message[1024];
    Call c = { .function = ((Held *)held)->function, .args = args, .arg_count = arg_count, .give = true };
    if (Py_Run(py, run_call, &c, message, sizeof message)) return true;
    H->set_error(py->vm, message);                            // last: what ran since may have set another
    return false;
}

// ---------- Life ----------

// pocketpy's print: a line of it is a line of the log
static void on_print(const char *text) {
    Py *py = py_of();
    if (!py) return;
    for (; *text; text++) {
        if (*text == '\n') {
            if (py->line_length) flush_line(py); else H->log(0, "");
            continue;
        }
        if (py->line_length + 2 > py->line_cap) {
            size_t cap = py->line_cap ? py->line_cap * 2 : 256;
            char *more = realloc(py->line, cap);
            if (!more) return;
            py->line = more;
            py->line_cap = cap;
        }
        py->line[py->line_length++] = *text;
    }
}

static void on_flush(void) {}
static int  on_getchr(void) { return EOF; }                   // input() gives ""
static char *no_file(const char *path, int *size) { (void)path; (void)size; return NULL; }

static void mark_all(void (*mark)(py_Ref, void *), void *ctx) {
    Py *py = py_of();
    if (!py) return;
    mark(&py->world, ctx);
    mark(&py->prelude, ctx);
    for (Held *h = py->held.next; h && h != &py->held; h = h->next) mark(&h->function, ctx);
    for (int i = 0; i < py->instance_count; i++) if (py->instances[i].used) mark(&py->instances[i].object, ctx);
    Py_MarkUndo(py, mark, ctx);
}

static bool start(Py *py, void *arg) {
    (void)arg;
    pk_current_vm->max_recursion_depth = 400;
    return Py_OpenValues(py) && Py_OpenVectors(py) && Py_OpenViews(py) && Py_OpenPrelude(py) && Py_OpenWorld(py);
}

static void initialize(void) {
    static bool done;
    if (done) return;
    done = true;
    py_AppCallbacks *app = py_appcallbacks();
    app->malloc = py_allocate;
    app->realloc = py_reallocate;
    app->free = py_release;
    py_initialize();
}

static void l_destroy(void *state) {
    Py *py = state;
    int index = py->index;
    VM *before = pk_current_vm;
    if (before == NULL || VM__index(before) == index) py_switchvm(0);
    py_freevm(index);                                         // its objects let go of the engine's
    if (before && VM__index(before) >= 0) pk_current_vm = before;
    states[index] = NULL;
    Py_CloseViews(py);
    Py_CloseValues(py);
    Py_CloseModules(py);
    free(py->instances);
    free(py->modules);
    free(py->line);
    free(py);
}

static void *l_create(ScriptVM *vm, const ScriptVMOptions *limits) {
    initialize();
    int index = 1;
    while (index < INTERPRETERS && states[index]) index++;
    Py *py = index < INTERPRETERS ? calloc(1, sizeof *py) : NULL;
    if (!py) {
        H->report_error(vm, index == INTERPRETERS ? "Python: too many games at once" : "Python: out of memory");
        return NULL;
    }
    py->vm = vm;
    py->index = index;
    py->held.prev = py->held.next = &py->held;
    py->world = py->prelude = *py_None();
    states[index] = py;
    VM *before = pk_current_vm;
    py_switchvm(index);
    py_setvmctx(py);
    py_Callbacks *callbacks = py_callbacks();
    callbacks->print = on_print;
    callbacks->flush = on_flush;
    callbacks->getchr = on_getchr;
    callbacks->importfile = no_file;
    callbacks->importhook = Py_ImportHook;
    callbacks->onbudget = on_budget;
    callbacks->gc_mark = mark_all;
    pk_current_vm = before;
    char message[1024], whole[1100];
    bool ok = Py_Run(py, start, NULL, message, sizeof message);
    if (limits) py->limits = *limits;                         // not for the start
    if (ok) return py;
    snprintf(whole, sizeof whole, "%s (starting Python)", message);
    H->report_error(vm, whole);
    l_destroy(py);
    return NULL;
}

static size_t l_memory_used(void *state) { return ((Py *)state)->memory; }

static bool l_check_syntax(const char *code, const char *name, char *err, size_t size) {
    initialize();
    VM *before = pk_current_vm;
    py_switchvm(0);
    py_StackRef sp = py_peek(0);
    bool ok = py_compile(code, name, EXEC_MODE, false);
    if (!ok) take_error(NULL, err, size);
    py_newnil(py_retval());
    py_clearexc(sp);
    pk_current_vm = before;
    return ok;
}

static const ScriptLanguage python = {
    .version = SCRIPT_LANGUAGE_VERSION, .name = "Python", .extensions = ".py",
    .create = l_create, .destroy = l_destroy, .run = l_run, .load_module = l_load_module,
    .new_instance = l_new_instance, .free_instance = l_free_instance, .call = l_call,
    .check_syntax = l_check_syntax, .memory_used = l_memory_used, .affected = Py_Affected,
    .hold_function = l_hold, .drop_function = l_drop, .call_function = l_call_function,
    .save = Py_SaveState, .load = Py_LoadState,
};

#if defined(_WIN32)
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
const ScriptLanguage *EbScript_Open(const ScriptHost *host) {
    if (!host || host->version != SCRIPT_LANGUAGE_VERSION) return NULL;
    H = host;
    return &python;
}
