// The JavaScript language (ScriptLanguage, engine/script_language.h): its state and limits, modules
// with their imports, the scripts of entities, hot reload and errors.
#include "js.h"
#include "prelude_js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const ScriptHost *H;

// A file scripts are made of. Its versions are modules of their own to QuickJS, which has no way to
// load one again: "scripts/a.js", then "scripts/a.js?1", ...
typedef struct Source {
    char name[128];
    int  version;
    bool used;                               // that version was loaded
    int *imports, import_count, import_cap;  // which sources it imports
    JSModuleDef *module;                     // of that version
} Source;

// An entity script: what its instances are made of
typedef struct Module {
    char    path[128];                       // what the engine calls it
    int     source;
    JSValue made_by;                         // a class, or undefined
    JSValue proto;                           // what instances inherit from
} Module;

typedef struct Instance { JSValue object; int module; bool used; } Instance;

#define GROW(list, count, cap, first) grow_list((void **)&(list), count, &(cap), first, sizeof *(list))

static bool grow_list(void **list, int count, int *cap, int first, size_t size) {
    if (count < *cap) return true;
    int n = *cap ? *cap * 2 : first;
    void *more = realloc(*list, (size_t)n * size);
    if (!more) return false;
    *list = more;
    *cap = n;
    return true;
}

// ---------- Limits ----------

// QuickJS asks every 10000 calls and turns of loops
static int interrupt(JSContext *ctx, void *opaque) {
    (void)ctx;
    Js *js = opaque;
    js->used += 10000;
    return js->limits.instruction_limit && js->used >= js->limits.instruction_limit;
}

void Js_Enter(Js *js) {
    if (js->depth++) return;
    js->used = 0;
    JS_UpdateStackTop(js->rt);
}

static void report(Js *js, const char *prefix) {
    char message[1024], whole[1100];
    Js_TakeError(js, message, sizeof message);
    snprintf(whole, sizeof whole, "%s%s", message, prefix);
    H->report_error(js->vm, whole);
}

static void on_rejection(JSContext *ctx, JSValueConst promise, JSValueConst reason, bool handled, void *opaque) {
    Js *js = opaque;
    if (!handled) {
        if (!GROW(js->rejected, js->rejected_count, js->rejected_cap, 8)) return;
        js->rejected[js->rejected_count].promise = JS_DupValue(ctx, promise);
        js->rejected[js->rejected_count++].reason = JS_DupValue(ctx, reason);
        return;
    }
    for (int i = 0; i < js->rejected_count; i++) {
        if (JS_VALUE_GET_PTR(js->rejected[i].promise) != JS_VALUE_GET_PTR(promise)) continue;
        JS_FreeValue(ctx, js->rejected[i].promise);
        JS_FreeValue(ctx, js->rejected[i].reason);
        js->rejected[i] = js->rejected[--js->rejected_count];
        return;
    }
}

static void run_jobs(Js *js) {
    JSContext *ctx;
    int left;
    while ((left = JS_ExecutePendingJob(js->rt, &ctx)) != 0) if (left < 0) report(js, "");
}

void Js_Leave(Js *js) {
    if (js->depth == 1) {
        run_jobs(js);
        while (js->rejected_count) {                          // nobody waits for these
            int last = --js->rejected_count;
            JSValue promise = js->rejected[last].promise;
            JS_Throw(js->ctx, js->rejected[last].reason);
            JS_FreeValue(js->ctx, promise);
            report(js, " (in a promise)");
        }
    }
    js->depth--;
}

// ---------- Errors ----------

bool Js_HasPosition(const char *message) {
    const char *p = strchr(message, ':');
    if (!p || p == message || p[1] < '0' || p[1] > '9') return false;
    for (const char *c = message; c < p; c++) if (*c == '\n') return false;
    p++;
    while (*p >= '0' && *p <= '9') p++;
    return *p == ':';
}

// The first place in a script a stack names: "    at update (scripts/a.js?2:12:5)". False if none.
static bool find_position(const char *stack, char *out, size_t size) {
    for (const char *line = stack; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        size_t length = strcspn(line, "\n");
        const char *start = line + strspn(line, " "), *end = line + length;
        if (strncmp(start, "at ", 3) == 0) start += 3;
        for (const char *p = start; p < end; p++) if (*p == '(') start = p + 1;
        if (end > start && end[-1] == ')') end--;
        const char *column = end, *number;
        while (column > start && column[-1] != ':') column--;
        if (column == start) continue;
        number = --column;                                    // at the last ':'
        while (number > start && number[-1] != ':') number--;
        if (number == start || *number < '0' || *number > '9' || *start == '<') continue;
        const char *name_end = number - 1;
        for (const char *p = start; p < number - 1; p++) if (*p == '?') { name_end = p; break; }
        snprintf(out, size, "%.*s:%.*s", (int)(name_end - start), start, (int)(column - number), number);
        return true;
    }
    return false;
}

void Js_TakeError(Js *js, char *out, size_t size) {
    JSContext *ctx = js->ctx;
    JSValue error = JS_GetException(ctx);
    char place[256] = "";
    const char *text = JS_ToCString(ctx, error), *stack = NULL;
    if (!text) JS_FreeValue(ctx, JS_GetException(ctx));
    if (JS_IsObject(error)) {
        JSValue s = JS_GetPropertyStr(ctx, error, "stack");
        if (JS_IsString(s)) stack = JS_ToCString(ctx, s);
        else if (JS_IsException(s)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, s);
    }
    const char *message = text ? text : "an error that cannot be shown";
    if (strcmp(message, "InternalError: interrupted") == 0) message = "instruction limit reached (endless loop?)";
    else if (strncmp(message, "InternalError: ", 15) == 0) message += 15;                 // "out of memory"
    else if (strncmp(message, "Error: ", 7) == 0) message += 7;
    if (Js_HasPosition(message) || !stack || !find_position(stack, place, sizeof place)) snprintf(out, size, "%s", message);
    else snprintf(out, size, "%s: %s", place, message);
    JS_FreeCString(ctx, text);
    JS_FreeCString(ctx, stack);
    JS_FreeValue(ctx, error);
}

// ---------- Modules ----------

static int find_source(Js *js, const char *name) {
    for (int i = 0; i < js->source_count; i++) if (strcmp(js->sources[i].name, name) == 0) return i;
    if (strlen(name) >= sizeof js->sources[0].name || !GROW(js->sources, js->source_count, js->source_cap, 16)) return -1;
    Source *s = &js->sources[js->source_count];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    return js->source_count++;
}

static void versioned(const Source *s, char *out, size_t size) {
    if (s->version) snprintf(out, size, "%s?%d", s->name, s->version);
    else snprintf(out, size, "%s", s->name);
}

static void plain_name(const char *module_name, char *out, size_t size) {
    snprintf(out, size, "%.*s", (int)strcspn(module_name, "?"), module_name);
}

// "./b.js" next to the file that imports it, "scripts/b.js" from the project's folder; ".js" may
// be left out. False if that is outside the project.
static bool resolve(const char *base, const char *wanted, char *out, size_t size) {
    char path[512];
    bool relative = strncmp(wanted, "./", 2) == 0 || strncmp(wanted, "../", 3) == 0;
    const char *slash = strrchr(base, '/');
    if (wanted[0] == '/' || strchr(wanted, ':') || strchr(wanted, '\\') || strchr(wanted, '?')) return false;
    int n = snprintf(path, sizeof path, "%.*s%s", relative && slash ? (int)(slash - base + 1) : 0, base, wanted);
    if (n < 0 || n >= (int)sizeof path) return false;
    size_t length = 0;
    out[0] = 0;
    for (char *part = path; part;) {
        char *next = strchr(part, '/');
        if (next) *next++ = 0;
        if (strcmp(part, "..") == 0) {
            if (!length) return false;
            char *up = strrchr(out, '/');
            length = up ? (size_t)(up - out) : 0;
            out[length] = 0;
        } else if (part[0] && strcmp(part, ".") != 0) {
            int wrote = snprintf(out + length, size - length, "%s%s", length ? "/" : "", part);
            if (wrote < 0 || length + (size_t)wrote >= size) return false;
            length += (size_t)wrote;
        }
        part = next;
    }
    const char *dot = strrchr(out, '.');
    if (!dot || (strcmp(dot, ".js") != 0 && strcmp(dot, ".mjs") != 0)) {
        if (length + 4 > size) return false;
        memcpy(out + length, ".js", 4);
    }
    return length > 0;
}

static char *normalize(JSContext *ctx, const char *base, const char *wanted, void *opaque) {
    Js *js = opaque;
    char from[128], name[128], full[160];
    plain_name(base, from, sizeof from);
    int importer = find_source(js, from), imported = resolve(from, wanted, name, sizeof name) ? find_source(js, name) : -1;
    if (importer < 0 || imported < 0) { JS_ThrowPlainError(ctx, "%s: cannot import '%s': not a script of the project", from, wanted); return NULL; }
    Source *s = &js->sources[importer];
    bool known = false;
    for (int i = 0; i < s->import_count && !known; i++) known = s->imports[i] == imported;
    if (!known && GROW(s->imports, s->import_count, s->import_cap, 8)) s->imports[s->import_count++] = imported;
    versioned(&js->sources[imported], full, sizeof full);
    return js_strdup(ctx, full);
}

static JSValue compile(JSContext *ctx, const char *code, const char *name) {
    return JS_Eval(ctx, code, strlen(code), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
}

static JSModuleDef *load_import(JSContext *ctx, const char *module_name, void *opaque) {
    Js *js = opaque;
    char name[128];
    plain_name(module_name, name, sizeof name);
    char *code = H->read_file(js->vm, name);
    int source = find_source(js, name);
    if (!code) {
        const char *importer = "";
        for (int i = 0; i < js->source_count; i++)
            for (int k = 0; k < js->sources[i].import_count; k++) if (js->sources[i].imports[k] == source) importer = js->sources[i].name;
        JS_ThrowPlainError(ctx, "%s: cannot import '%s': no such file", importer, name);
        return NULL;
    }
    if (source >= 0) js->sources[source].used = true;
    JSValue module = compile(ctx, code, module_name);
    H->free_text(code);
    if (JS_IsException(module)) return NULL;
    JSModuleDef *m = JS_VALUE_GET_PTR(module);
    JS_FreeValue(ctx, module);                                // the context keeps it
    if (source >= 0) js->sources[source].module = m;
    return m;
}

// Runs a file as a new module, and what it imports that has not run yet. NULL (an exception) if it fails.
static JSModuleDef *run_module(Js *js, const char *code, const char *name) {
    JSContext *ctx = js->ctx;
    int source = find_source(js, name);
    if (source < 0) { JS_ThrowRangeError(ctx, "%s: too long a path", name); return NULL; }
    Source *s = &js->sources[source];
    if (s->used) s->version++;
    s->used = true;
    s->import_count = 0;
    char full[160];
    versioned(s, full, sizeof full);
    JSValue module = compile(ctx, code, full);
    if (JS_IsException(module)) return NULL;
    JSModuleDef *m = JS_VALUE_GET_PTR(module);
    if (JS_ResolveModule(ctx, module) < 0) { JS_FreeValue(ctx, module); return NULL; }
    JSValue promise = JS_EvalFunction(ctx, module);
    if (JS_IsException(promise)) return NULL;
    run_jobs(js);
    JSPromiseStateEnum state = JS_PromiseState(ctx, promise);
    if (state == JS_PROMISE_REJECTED) {
        on_rejection(ctx, promise, JS_UNDEFINED, true, js);   // reported here
        JS_Throw(ctx, JS_PromiseResult(ctx, promise));
    } else if (state == JS_PROMISE_PENDING) JS_ThrowPlainError(ctx, "waits (await) for something that does not come while it is loaded");
    JS_FreeValue(ctx, promise);
    if (JS_HasException(ctx)) return NULL;
    js->sources[source].module = m;
    return m;
}

// Names the file even if the error does not say where it happened
static void report_in(Js *js, const char *name) {
    char message[1024], whole[1200];
    Js_TakeError(js, message, sizeof message);
    bool named = Js_HasPosition(message) || strncmp(message, name, strlen(name)) == 0;
    snprintf(whole, sizeof whole, "%s%s%s", named ? "" : name, named ? "" : ": ", message);
    H->report_error(js->vm, whole);
}

static bool js_run(void *state, const char *code, const char *name) {
    Js *js = state;
    Js_Enter(js);
    bool ok = run_module(js, code, name) != NULL;
    if (!ok) report_in(js, name);
    Js_Leave(js);
    return ok;
}

// What a module's instances are made of, from what it exports: a class, an object, or functions
static bool read_exports(Js *js, JSModuleDef *m, JSValue *made_by, JSValue *proto) {
    JSContext *ctx = js->ctx;
    *made_by = *proto = JS_UNDEFINED;
    JSValue space = JS_GetModuleNamespace(ctx, m);
    if (JS_IsException(space)) return false;
    JSValue exported = JS_GetPropertyStr(ctx, space, "default");
    if (JS_IsConstructor(ctx, exported)) {
        *made_by = exported;
        *proto = JS_GetPropertyStr(ctx, exported, "prototype");
    } else if (JS_IsObject(exported) && !JS_IsFunction(ctx, exported)) {
        *proto = exported;
    } else {
        bool none = JS_IsUndefined(exported);
        JS_FreeValue(ctx, exported);
        JSPropertyEnum *names = NULL;
        uint32_t count = 0;
        // A plain object of them: a module's own object cannot be inherited from and written to
        if (none && JS_GetOwnPropertyNames(ctx, &names, &count, space, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0 && count) {
            *proto = JS_NewObject(ctx);
            for (uint32_t i = 0; i < count; i++) JS_SetProperty(ctx, *proto, names[i].atom, JS_GetProperty(ctx, space, names[i].atom));
        }
        JS_FreePropertyEnum(ctx, names, count);
    }
    JS_FreeValue(ctx, space);
    if (JS_IsObject(*proto)) return true;
    JS_FreeValue(ctx, *made_by);
    JS_FreeValue(ctx, *proto);
    if (!JS_HasException(ctx)) JS_ThrowPlainError(ctx, "an entity script exports a class (export default class ...), an object or functions");
    return false;
}

static bool js_load_module(void *state, const char *path, const char *code, const char *name) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    JSValue made_by = JS_UNDEFINED, proto = JS_UNDEFINED;
    Js_Enter(js);
    JSModuleDef *m = run_module(js, code, name);
    bool ok = m && read_exports(js, m, &made_by, &proto);
    if (!ok) {
        report_in(js, name);
    } else {
        int i = 0;
        while (i < js->module_count && strcmp(js->modules[i].path, path) != 0) i++;
        ok = i < js->module_count || GROW(js->modules, js->module_count, js->module_cap, 16);
        if (ok && i == js->module_count) {
            js->modules[js->module_count++] = (Module){ .made_by = JS_UNDEFINED, .proto = JS_UNDEFINED };
            snprintf(js->modules[i].path, sizeof js->modules[i].path, "%s", path);
        }
        if (ok) {
            Module *module = &js->modules[i];
            JS_FreeValue(ctx, module->made_by);
            JS_FreeValue(ctx, module->proto);
            module->made_by = made_by;
            module->proto = proto;
            module->source = find_source(js, name);
            // The ones that run go on with the new functions and keep what they know
            for (int k = 0; k < js->instance_count; k++)
                if (js->instances[k].used && js->instances[k].module == i) JS_SetPrototype(ctx, js->instances[k].object, proto);
        }
    }
    Js_Leave(js);
    return ok;
}

// ---------- Entities ----------

static int js_new_instance(void *state, const char *path, Entity entity) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    int m = 0, i = 0;
    while (m < js->module_count && strcmp(js->modules[m].path, path) != 0) m++;
    if (m == js->module_count) return 0;
    Js_Enter(js);
    JSValue id = JS_NewInt64(ctx, entity);
    JSValue object = JS_IsUndefined(js->modules[m].made_by) ? JS_NewObjectProto(ctx, js->modules[m].proto)
                                                            : JS_CallConstructor(ctx, js->modules[m].made_by, 1, (JSValueConst *)&id);
    bool ok = !JS_IsException(object) && JS_SetPropertyStr(ctx, object, "entity", id) >= 0 &&
              JS_SetPropertyStr(ctx, object, "world", JS_DupValue(ctx, js->world)) >= 0;
    if (ok) {
        i = js->free_from;
        while (i < js->instance_count && js->instances[i].used) i++;
        ok = i < js->instance_count || GROW(js->instances, js->instance_count, js->instance_cap, 64);
    }
    if (ok) {
        if (i == js->instance_count) js->instance_count++;
        js->instances[i] = (Instance){ object, m, true };
        js->free_from = i + 1;
    } else {
        report_in(js, js->sources[js->modules[m].source].name);
        JS_FreeValue(ctx, object);
    }
    Js_Leave(js);
    return ok ? i + 1 : 0;
}

static void js_free_instance(void *state, int instance) {
    Js *js = state;
    Instance *in = &js->instances[instance - 1];
    in->used = false;
    if (instance - 1 < js->free_from) js->free_from = instance - 1;
    JSValue object = in->object;
    in->object = JS_UNDEFINED;
    JS_FreeValue(js->ctx, object);
}

static ScriptCallResult js_call(void *state, int instance, const char *function, const ScriptValue *args, int arg_count) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    enum { MAX_ARGS = 8 };
    JSValue values[MAX_ARGS], object = JS_DupValue(ctx, js->instances[instance - 1].object);      // it may end while it runs
    ScriptCallResult result = SCRIPT_CALL_MISSING;
    int n = 0;
    Js_Enter(js);
    JSValue f = JS_GetPropertyStr(ctx, object, function);
    if (JS_IsException(f)) result = SCRIPT_CALL_FAILED;
    else if (JS_IsFunction(ctx, f)) {
        result = SCRIPT_CALL_OK;
        for (; n < arg_count && n < MAX_ARGS && result == SCRIPT_CALL_OK; n++) {
            values[n] = Js_FromHost(js, &args[n]);
            if (JS_IsException(values[n])) result = SCRIPT_CALL_FAILED;
        }
        if (result == SCRIPT_CALL_OK) {
            JSValue given = JS_Call(ctx, f, object, n, (JSValueConst *)values);
            if (JS_IsException(given)) result = SCRIPT_CALL_FAILED;
            JS_FreeValue(ctx, given);
        }
        for (int i = 0; i < n; i++) JS_FreeValue(ctx, values[i]);
    }
    if (result == SCRIPT_CALL_FAILED) report_in(js, js->sources[js->modules[js->instances[instance - 1].module].source].name);
    JS_FreeValue(ctx, f);
    JS_FreeValue(ctx, object);
    Js_Leave(js);
    return result;
}

// ---------- Hot reload ----------

// The file and everything that imports it, however far away, becomes a new version. The entity
// scripts among them have to run again to use it.
static int js_affected(void *state, const char *name, char (*paths)[128], int max) {
    Js *js = state;
    int n = 0, changed = -1;
    for (int i = 0; i < js->source_count; i++) if (strcmp(js->sources[i].name, name) == 0) changed = i;
    bool *hit = changed >= 0 ? calloc((size_t)js->source_count, sizeof *hit) : NULL;
    if (!hit) return 0;
    hit[changed] = true;
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < js->source_count; i++)
            for (int k = 0; !hit[i] && k < js->sources[i].import_count; k++)
                if (hit[js->sources[i].imports[k]]) hit[i] = more = true;
    }
    for (int i = 0; i < js->source_count; i++)
        if (hit[i] && js->sources[i].used) { js->sources[i].version++; js->sources[i].used = false; }
    for (int i = 0; i < js->module_count && n < max; i++)
        if (hit[js->modules[i].source]) snprintf(paths[n++], sizeof paths[0], "%s", js->modules[i].path);
    free(hit);
    return n;
}

// ---------- Functions the engine keeps ----------

static void *js_hold(void *state, void *function) {
    Js *js = state;
    Held *h = malloc(sizeof *h);
    if (!h) return NULL;
    h->function = JS_DupValue(js->ctx, JS_MKPTR(JS_TAG_OBJECT, function));
    h->next = js->held.next;
    h->prev = &js->held;
    h->next->prev = js->held.next = h;
    return h;
}

static void js_drop(void *state, void *held) {
    Held *h = held;
    h->prev->next = h->next;
    h->next->prev = h->prev;
    JS_FreeValue(((Js *)state)->ctx, h->function);
    free(h);
}

static bool js_call_function(void *state, void *held, const ScriptValue *args, int arg_count) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    enum { MAX_ARGS = 16 };
    JSValue values[MAX_ARGS], f = JS_DupValue(ctx, ((Held *)held)->function), given = JS_UNDEFINED;
    int n = 0;
    bool ok = true;
    char message[1024];
    Js_Enter(js);
    for (; ok && n < arg_count && n < MAX_ARGS; n++) {
        values[n] = Js_FromHost(js, &args[n]);
        ok = !JS_IsException(values[n]);
    }
    if (ok) {
        given = JS_Call(ctx, f, JS_UNDEFINED, n, (JSValueConst *)values);
        ok = !JS_IsException(given);
    }
    if (ok && !JS_IsUndefined(given) && !JS_IsPromise(given)) {
        Row row;
        Row_Begin(&row, ctx);
        ok = Row_Add(&row, given);
        if (ok && !H->give(js->vm, row.values, row.count)) { Js_ThrowHostError(js); ok = false; }
        Row_End(&row);
    }
    if (!ok) Js_TakeError(js, message, sizeof message);
    JS_FreeValue(ctx, given);
    for (int i = 0; i < n; i++) JS_FreeValue(ctx, values[i]);
    JS_FreeValue(ctx, f);
    Js_Leave(js);
    if (!ok) H->set_error(js->vm, message);                   // last: what ran since may have set another
    return ok;
}

// ---------- Life ----------

static JSValue log_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc;
    int level = 0;
    const char *text = JS_ToInt32(ctx, &level, argv[0]) == 0 ? JS_ToCString(ctx, argv[1]) : NULL;
    if (!text) return JS_EXCEPTION;
    H->log(level, text);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

// For saved games, to the prelude: where a component view is, [entity, "Light.color"]; whether something is an object of the engine;
// what the files that were loaded export, { name: exports }
static JSValue view_of(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc;
    const ScriptView *view = Js_GetView(js_of(ctx), argv[0]);
    char path[256];
    if (!view || !ScriptView_Path(view, path, sizeof path)) return JS_UNDEFINED;
    JSValue list = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, list, 0, JS_NewInt64(ctx, view->entity));
    JS_SetPropertyUint32(ctx, list, 1, JS_NewString(ctx, path));
    return list;
}

static JSValue is_live(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc;
    return JS_NewBool(ctx, JS_GetOpaque(argv[0], js_of(ctx)->live_class) != NULL);
}

static JSValue all_exports(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc; (void)argv;
    Js *js = js_of(ctx);
    JSValue all = JS_NewObjectProto(ctx, JS_NULL);
    for (int i = 0; i < js->source_count; i++)
        if (js->sources[i].module) JS_SetPropertyStr(ctx, all, js->sources[i].name, JS_GetModuleNamespace(ctx, js->sources[i].module));
    return all;
}

// ---------- Saved games (the prelude does the work) ----------

// [[entity, object, name of its file], ...]
static JSValue list_objects(Js *js, const int *instances, const Entity *entities, int count) {
    JSContext *ctx = js->ctx;
    JSValue list = JS_NewArray(ctx);
    for (int i = 0; i < count; i++) {
        const Instance *in = &js->instances[instances[i] - 1];
        JSValue one = JS_NewArray(ctx);
        JS_SetPropertyUint32(ctx, one, 0, JS_NewInt64(ctx, entities[i]));
        JS_SetPropertyUint32(ctx, one, 1, JS_DupValue(ctx, in->object));
        JS_SetPropertyUint32(ctx, one, 2, JS_NewString(ctx, js->sources[js->modules[in->module].source].name));
        JS_SetPropertyUint32(ctx, list, (uint32_t)i, one);
    }
    return list;
}

static bool js_save(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    Js_Enter(js);
    uint64_t limit = js->limits.instruction_limit;
    js->limits.instruction_limit = 0;                         // (as long as it takes: this is not the script's doing)
    JSValue list = list_objects(js, instances, entities, count);
    JSValue text = JS_Call(ctx, js->save, JS_UNDEFINED, 1, (JSValueConst *)&list);
    size_t size = 0;
    const char *bytes = JS_IsException(text) ? NULL : JS_ToCStringLen(ctx, &size, text);
    if (bytes) write(context, bytes, size); else report_in(js, "Save");
    JS_FreeCString(ctx, bytes);
    JS_FreeValue(ctx, text);
    JS_FreeValue(ctx, list);
    js->limits.instruction_limit = limit;
    Js_Leave(js);
    return bytes != NULL;
}

static bool js_load(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    Js_Enter(js);
    uint64_t limit = js->limits.instruction_limit;
    js->limits.instruction_limit = 0;
    JSValue args[2] = { list_objects(js, instances, entities, count), JS_NewStringLen(ctx, bytes, size) };
    JSValue done = JS_Call(ctx, js->load, JS_UNDEFINED, 2, (JSValueConst *)args);
    bool ok = !JS_IsException(done);
    if (!ok) report_in(js, "Load");
    JS_FreeValue(ctx, done);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    js->limits.instruction_limit = limit;
    Js_Leave(js);
    return ok;
}

static bool open_prelude(Js *js) {
    JSContext *ctx = js->ctx;
    char *code = malloc(prelude_js_size + 1);                 // JS_Eval wants a 0 at the end
    if (!code) return false;
    memcpy(code, prelude_js, prelude_js_size);
    code[prelude_js_size] = 0;
    JSValue f = JS_Eval(ctx, code, prelude_js_size, "<prelude>", JS_EVAL_TYPE_GLOBAL);
    free(code);
    JSValue log = JS_NewCFunction(ctx, log_text, "log", 2);
    JSValue args[4] = { log, JS_NewCFunction(ctx, view_of, "view", 1), JS_NewCFunction(ctx, is_live, "live", 1), JS_NewCFunction(ctx, all_exports, "files", 0) };
    JSValue result = JS_IsException(f) ? JS_EXCEPTION : JS_Call(ctx, f, JS_UNDEFINED, 4, (JSValueConst *)args);
    bool ok = !JS_IsException(result);
    if (ok) {
        js->save = JS_GetPropertyStr(ctx, result, "save");
        js->load = JS_GetPropertyStr(ctx, result, "load");
    }
    JS_FreeValue(ctx, result);
    for (int i = 0; i < 4; i++) JS_FreeValue(ctx, args[i]);
    JS_FreeValue(ctx, f);
    return ok;
}

static void js_destroy(void *state) {
    Js *js = state;
    JSContext *ctx = js->ctx;
    for (int i = 0; i < js->instance_count; i++) JS_FreeValue(ctx, js->instances[i].object);
    for (int i = 0; i < js->module_count; i++) { JS_FreeValue(ctx, js->modules[i].made_by); JS_FreeValue(ctx, js->modules[i].proto); }
    for (int i = 0; i < js->rejected_count; i++) { JS_FreeValue(ctx, js->rejected[i].promise); JS_FreeValue(ctx, js->rejected[i].reason); }
    for (int i = 0; i < js->source_count; i++) free(js->sources[i].imports);
    JS_FreeValue(ctx, js->save);
    JS_FreeValue(ctx, js->load);
    Js_CloseViews(js);
    Js_CloseValues(js);
    JS_FreeContext(ctx);
    JS_FreeRuntime(js->rt);
    free(js->instances);
    free(js->modules);
    free(js->rejected);
    free(js->sources);
    free(js->view_names);
    free(js);
}

static void *js_create(ScriptVM *vm, const ScriptVMOptions *limits) {
    Js *js = calloc(1, sizeof *js);
    if (!js) return NULL;
    js->vm = vm;
    js->save = js->load = JS_UNDEFINED;
    if (limits) js->limits = *limits;
    js->rt = JS_NewRuntime();
    js->ctx = js->rt ? JS_NewContext(js->rt) : NULL;
    if (!js->ctx) {
        if (js->rt) JS_FreeRuntime(js->rt);
        free(js);
        return NULL;
    }
    JS_SetRuntimeOpaque(js->rt, js);
    JS_SetMaxStackSize(js->rt, 384 * 1024);                   // the main thread has 1 MB on Windows
    if (js->limits.memory_limit) JS_SetMemoryLimit(js->rt, js->limits.memory_limit);
    JS_SetInterruptHandler(js->rt, interrupt, js);
    JS_SetModuleLoaderFunc(js->rt, normalize, load_import, js);
    JS_SetHostPromiseRejectionTracker(js->rt, on_rejection, js);
    Js_Enter(js);
    bool ok = Js_OpenViews(js) && Js_OpenValues(js) && open_prelude(js);
    if (!ok) {
        if (!JS_HasException(js->ctx)) Js_ThrowHostError(js);
        report(js, " (starting JavaScript)");
    }
    Js_Leave(js);
    if (ok) return js;
    js_destroy(js);
    return NULL;
}

static size_t js_memory_used(void *state) {
    JSMemoryUsage usage;
    JS_ComputeMemoryUsage(((Js *)state)->rt, &usage);
    return (size_t)usage.malloc_size;
}

// What a file imports is not looked at
static JSModuleDef *no_import(JSContext *ctx, const char *name, void *opaque) { (void)opaque; return JS_NewCModule(ctx, name, NULL); }

static bool js_check_syntax(const char *code, const char *name, char *err, size_t size) {
    Js js = { 0 };
    js.rt = JS_NewRuntime();
    js.ctx = js.rt ? JS_NewContext(js.rt) : NULL;
    if (!js.ctx) { snprintf(err, size, "out of memory"); return false; }
    JS_SetModuleLoaderFunc(js.rt, NULL, no_import, NULL);
    JSValue module = compile(js.ctx, code, name);
    bool ok = !JS_IsException(module);
    if (!ok) Js_TakeError(&js, err, size);
    JS_FreeValue(js.ctx, module);
    JS_FreeContext(js.ctx);
    JS_FreeRuntime(js.rt);
    return ok;
}

static const ScriptLanguage javascript = {
    .version = SCRIPT_LANGUAGE_VERSION, .name = "JavaScript", .extensions = ".js;.mjs",
    .create = js_create, .destroy = js_destroy, .run = js_run, .load_module = js_load_module,
    .new_instance = js_new_instance, .free_instance = js_free_instance, .call = js_call,
    .check_syntax = js_check_syntax, .memory_used = js_memory_used, .affected = js_affected,
    .hold_function = js_hold, .drop_function = js_drop, .call_function = js_call_function, .save = js_save, .load = js_load,
};

#if defined(_WIN32)
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
const ScriptLanguage *EbScript_Open(const ScriptHost *host) {
    if (!host || host->version != SCRIPT_LANGUAGE_VERSION) return NULL;
    H = host;
    return &javascript;
}
