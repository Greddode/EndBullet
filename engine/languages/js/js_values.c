// Values between JavaScript and the engine: plain data is copied, functions are wrapped, and what
// has an identity in the engine (an Inventory, a level's data) is a live object here.
#include "js.h"
#include "script_api.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 48
#define MAX_RESULTS 16

struct Live {
    Js         *js;
    const void *id;                          // the engine's address
    int         object;                      // kept (ScriptHost.keep)
    bool        table;                       // a plain table: a list, or names to values
    JSValue     value;                       // the JavaScript object, not counted as a reference
    Live       *next;
};

typedef struct {
    Js   *js;
    int   function;                          // kept
    int   self;                              // kept: what it is called on, or 0
    int   results;                           // how many it is declared to give; 0: not declared
    bool  object, method;
} Function;

// ---------- To the engine ----------

void Row_Begin(Row *row, JSContext *ctx) {
    row->ctx = ctx;
    row->values = row->few;
    row->text = row->few_text;
    row->count = row->text_count = 0;
    row->cap = (int)(sizeof row->few / sizeof *row->few);
    row->text_cap = (int)(sizeof row->few_text / sizeof *row->few_text);
}

void Row_End(Row *row) {
    for (int i = 0; i < row->text_count; i++) JS_FreeCString(row->ctx, row->text[i]);
    if (row->values != row->few) js_free(row->ctx, row->values);
    if (row->text != row->few_text) js_free(row->ctx, (void *)row->text);
}

// Twice the room, moving out of the few there are to begin with
static void *grow(JSContext *ctx, const void *old, const void *few, int *cap, size_t size) {
    void *n = old == few ? js_malloc(ctx, (size_t)*cap * 2 * size) : js_realloc(ctx, (void *)old, (size_t)*cap * 2 * size);
    if (!n) return NULL;
    if (old == few) memcpy(n, old, (size_t)*cap * size);
    *cap *= 2;
    return n;
}

bool Row_AddValue(Row *row, ScriptValue value) {
    if (row->count == row->cap) {
        ScriptValue *n = grow(row->ctx, row->values, row->few, &row->cap, sizeof *n);
        if (!n) return false;
        row->values = n;
    }
    row->values[row->count++] = value;
    return true;
}

static bool add_kind(Row *row, ScriptValueKind kind) { return Row_AddValue(row, (ScriptValue){ .kind = kind }); }

static bool add_text(Row *row, const char *text, size_t length) {      // takes the text
    if (!text) return false;
    if (row->text_count == row->text_cap) {
        const char **n = grow(row->ctx, (void *)row->text, row->few_text, &row->text_cap, sizeof *n);
        if (!n) { JS_FreeCString(row->ctx, text); return false; }
        row->text = n;
    }
    row->text[row->text_count++] = text;
    return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_STRING, .as.string = text, .length = length });
}

static bool add_number(Row *row, double x) {
    // Whole numbers go as such, for the functions that ask for one
    if (x >= -9007199254740992.0 && x <= 9007199254740992.0 && x == (double)(int64_t)x && !(x == 0 && signbit(x)))
        return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = (int64_t)x });
    return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_NUMBER, .as.number = x });
}

// "12" and "-3" are numbers in the engine's tables; a property's name is always text here
static bool whole_number(const char *s, int64_t *out) {
    const char *p = s + (*s == '-');
    if (*p < '0' || *p > '9' || (*p == '0' && (p[1] || p != s)) || strlen(p) > 15) return false;
    int64_t n = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') return false;
        n = n * 10 + (*p - '0');
    }
    *out = *s == '-' ? -n : n;
    return true;
}

static bool add_key(Row *row, JSAtom atom) {
    uint32_t index;
    if (js_atom_index(atom, &index)) return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = index });
    const char *text = JS_AtomToCString(row->ctx, atom);
    int64_t n;
    if (text && whole_number(text, &n)) {
        JS_FreeCString(row->ctx, text);
        return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = n });
    }
    return add_text(row, text, text ? strlen(text) : 0);
}

static bool add(Row *row, JSValueConst value, int depth);

static bool add_list(Row *row, JSValueConst value, int64_t length, int depth) {
    if (!add_kind(row, SCRIPT_TABLE)) return false;
    for (int64_t i = 0; i < length; i++) {
        JSValue item = JS_GetPropertyInt64(row->ctx, value, i);
        bool ok = !JS_IsException(item);
        if (ok && !JS_IsUndefined(item) && !JS_IsNull(item))
            ok = Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = i + 1 }) && add(row, item, depth + 1);
        JS_FreeValue(row->ctx, item);
        if (!ok) return false;
    }
    return add_kind(row, SCRIPT_END);
}

static bool add_view(Row *row, Js *js, ScriptView view, int depth) {
    if (!add_kind(row, SCRIPT_TABLE)) return false;
    for (int i = 0, n = H->view_count(&view); i < n; i++) {
        const char *name = H->view_name(&view, i);
        ScriptValue v, key = { .kind = SCRIPT_INTEGER, .as.integer = i + 1 };
        ScriptView sub;
        if (name) key = (ScriptValue){ .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) };
        int got = H->view_get(js->vm, &view, i, &v, &sub);
        if (!got) { Js_ThrowHostError(js); return false; }
        if (got == 1 && v.kind == SCRIPT_ENTITY && !v.as.entity) continue;
        if (!Row_AddValue(row, key) || !(got == 1 ? Row_AddValue(row, v) : add_view(row, js, sub, depth + 1))) return false;
    }
    return add_kind(row, SCRIPT_END);
}

static bool add_object(Row *row, JSValueConst value, int depth) {
    JSContext *ctx = row->ctx;
    Js *js = js_of(ctx);
    const Function *f = JS_GetOpaque(value, js->function_class);
    if (f) return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = f->function });
    const Live *live = JS_GetOpaque(value, js->live_class);
    if (live) return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = live->object });
    if (JS_IsFunction(ctx, value))
        return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_CALLBACK, .as.callback = { JS_VALUE_GET_PTR(value), js } });
    const ScriptView *view = Js_GetView(js, value);
    if (view) return add_view(row, js, *view, depth);
    if (depth >= MAX_DEPTH) { JS_ThrowTypeError(ctx, "an object nested too deeply to give to the engine (does it contain itself?)"); return false; }
    if (JS_IsMap(value)) { JS_ThrowTypeError(ctx, "the engine takes no Map: give it Object.fromEntries(map)"); return false; }
    if (JS_IsSet(value)) { JS_ThrowTypeError(ctx, "the engine takes no Set: give it [...set]"); return false; }
    if (JS_IsPromise(value)) { JS_ThrowTypeError(ctx, "the engine takes no Promise: await it first"); return false; }
    if (JS_IsArray(value) || JS_GetTypedArrayType(value) >= 0) {
        int64_t length;
        return JS_GetLength(ctx, value, &length) == 0 && add_list(row, value, length, depth);
    }
    JSPropertyEnum *names;
    uint32_t count;
    if (JS_GetOwnPropertyNames(ctx, &names, &count, value, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) return false;
    bool ok = add_kind(row, SCRIPT_TABLE);
    for (uint32_t i = 0; ok && i < count; i++) {
        JSValue item = JS_GetProperty(ctx, value, names[i].atom);
        ok = !JS_IsException(item);
        if (ok && !JS_IsUndefined(item) && !JS_IsNull(item)) ok = add_key(row, names[i].atom) && add(row, item, depth + 1);
        JS_FreeValue(ctx, item);
    }
    JS_FreePropertyEnum(ctx, names, count);
    return ok && add_kind(row, SCRIPT_END);
}

static bool add(Row *row, JSValueConst value, int depth) {
    JSContext *ctx = row->ctx;
    switch (JS_VALUE_GET_NORM_TAG(value)) {
    case JS_TAG_UNDEFINED: case JS_TAG_NULL: return add_kind(row, SCRIPT_NIL);
    case JS_TAG_BOOL: return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_BOOL, .as.boolean = JS_VALUE_GET_BOOL(value) != 0 });
    case JS_TAG_INT: return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = JS_VALUE_GET_INT(value) });
    case JS_TAG_FLOAT64: return add_number(row, JS_VALUE_GET_FLOAT64(value));
    case JS_TAG_OBJECT: return add_object(row, value, depth);
    default: break;
    }
    if (JS_IsString(value)) {
        size_t length;
        const char *text = JS_ToCStringLen(ctx, &length, value);
        return add_text(row, text, length);
    }
    if (JS_IsBigInt(value)) {
        int64_t n;
        return JS_ToBigInt64(ctx, &n, value) == 0 && Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = n });
    }
    JS_ThrowTypeError(ctx, "the engine takes no value of this kind");
    return false;
}

bool Row_Add(Row *row, JSValueConst value) { return add(row, value, 0); }

bool Js_ToEntity(JSContext *ctx, JSValueConst value, Entity *out) {
    *out = ENTITY_NULL;
    if (JS_IsUndefined(value) || JS_IsNull(value)) return true;
    double x = -1;
    if (JS_IsNumber(value) && JS_ToFloat64(ctx, &x, value) < 0) return false;
    if (!(x >= 0 && x <= UINT32_MAX && x == floor(x))) { JS_ThrowTypeError(ctx, "expected an entity"); return false; }
    *out = (Entity)x;
    return true;
}

// ---------- From the engine ----------

JSValue Js_ThrowHostError(Js *js) {
    char text[1024];                         // making the exception may use the engine's buffer
    snprintf(text, sizeof text, "%s", H->error(js->vm));
    return JS_ThrowPlainError(js->ctx, "%s", text);
}

static JSValue copy_table(Js *js, int slot, int depth);
static JSValue live_object(Js *js, const ScriptValue *v);

static JSValue from_host(Js *js, const ScriptValue *v, int depth) {
    JSContext *ctx = js->ctx;
    switch (v->kind) {
    case SCRIPT_BOOL:    return JS_NewBool(ctx, v->as.boolean);
    case SCRIPT_INTEGER: return v->as.integer > 9007199254740992 || v->as.integer < -9007199254740992 ? JS_NewBigInt64(ctx, v->as.integer) : JS_NewInt64(ctx, v->as.integer);
    case SCRIPT_NUMBER:  return JS_NewNumber(ctx, v->as.number);
    case SCRIPT_STRING:  return JS_NewStringLen(ctx, v->as.string, v->length);
    case SCRIPT_ENTITY:  return v->as.entity ? JS_NewInt64(ctx, v->as.entity) : JS_UNDEFINED;
    case SCRIPT_TABLE:   return copy_table(js, v->as.slot, depth);
    case SCRIPT_OBJECT:  return live_object(js, v);
    case SCRIPT_FUNCTION: return Js_NewFunction(js, v, NULL, NULL, 0);
    default:             return JS_UNDEFINED;
    }
}

JSValue Js_FromHost(Js *js, const ScriptValue *v) { return from_host(js, v, 0); }

// The property an engine table's key is called here
static JSAtom key_atom(Js *js, const ScriptValue *key) {
    if (key->kind == SCRIPT_STRING) return JS_NewAtomLen(js->ctx, key->as.string, key->length);
    if (key->kind == SCRIPT_INTEGER && key->as.integer >= 0 && key->as.integer < INT32_MAX) return JS_NewAtomUInt32(js->ctx, (uint32_t)key->as.integer);
    JSValue name = from_host(js, key, MAX_DEPTH);
    JSAtom atom = JS_IsException(name) ? JS_ATOM_NULL : JS_ValueToAtom(js->ctx, name);
    JS_FreeValue(js->ctx, name);
    return atom;
}

static JSValue copy_table(Js *js, int slot, int depth) {
    JSContext *ctx = js->ctx;
    if (depth >= MAX_DEPTH) return JS_ThrowTypeError(ctx, "a table nested too deeply (does it contain itself?)");
    int length = H->list_length(js->vm, slot), cursor = 0, mark = H->mark(js->vm);
    JSValue result = length >= 0 ? JS_NewArray(ctx) : JS_NewObject(ctx);
    ScriptValue key, value;
    bool ok = !JS_IsException(result);
    while (ok && H->next(js->vm, slot, false, &cursor, &key, &value)) {
        JSValue item = from_host(js, &value, depth + 1);
        ok = !JS_IsException(item);
        if (ok && length >= 0) ok = JS_SetPropertyUint32(ctx, result, (uint32_t)(key.as.integer - 1), item) >= 0;
        else if (ok) {
            JSAtom atom = key_atom(js, &key);
            ok = atom != JS_ATOM_NULL && JS_DefinePropertyValue(ctx, result, atom, item, JS_PROP_C_W_E) >= 0;     // ("__proto__" is a name like any other)
            JS_FreeAtom(ctx, atom);
        }
    }
    H->reset(js->vm, mark);
    if (ok) return result;
    JS_FreeValue(ctx, result);
    return JS_EXCEPTION;
}

// ---------- Functions of the engine ----------

static void function_finalizer(JSRuntime *rt, JSValueConst value) {
    Js *js = JS_GetRuntimeOpaque(rt);
    Function *f = JS_GetOpaque(value, js->function_class);
    if (!f) return;
    H->drop(js->vm, f->function);
    js_free_rt(rt, f);
}

static JSValue function_call(JSContext *ctx, JSValueConst self, JSValueConst this_value, int argc, JSValueConst *argv, int flags) {
    (void)flags;
    Js *js = js_of(ctx);
    const Function *f = JS_GetOpaque(self, js->function_class);
    int results = f->results, function = f->function;
    bool object = f->object;
    Row row;
    Row_Begin(&row, ctx);
    bool ok = true;
    const Live *on = f->method ? JS_GetOpaque(this_value, js->live_class) : NULL;
    if (f->self || on) ok = Row_AddValue(&row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = f->self ? f->self : on->object });
    for (int i = 0; ok && i < argc; i++) ok = Row_Add(&row, argv[i]);
    JSValue result = JS_EXCEPTION;
    if (ok) {
        ScriptValue values[MAX_RESULTS];
        int count = 0, mark = H->mark(js->vm);
        JSValue kept = JS_DupValue(ctx, self);               // the call may drop the last reference to it
        if (!H->call(js->vm, function, row.values, row.count, object, values, MAX_RESULTS, &count)) Js_ThrowHostError(js);
        else if (results ? results > 1 : count > 1) {
            int n = results ? results : count < MAX_RESULTS ? count : MAX_RESULTS;
            result = JS_NewArray(ctx);
            for (int i = 0; i < n && !JS_IsException(result); i++) {
                JSValue item = i < count ? Js_FromHost(js, &values[i]) : JS_UNDEFINED;
                if (JS_IsException(item) || JS_SetPropertyUint32(ctx, result, (uint32_t)i, item) < 0) { JS_FreeValue(ctx, result); result = JS_EXCEPTION; }
            }
        } else result = count ? Js_FromHost(js, &values[0]) : JS_UNDEFINED;
        H->reset(js->vm, mark);
        JS_FreeValue(ctx, kept);
    }
    Row_End(&row);
    return result;
}

JSValue Js_NewFunction(Js *js, const ScriptValue *function, const char *module, const char *name, int self) {
    JSContext *ctx = js->ctx;
    // The same function again: the one there is
    const void *id = H->identity(js->vm, function->as.slot);
    size_t cell = ((uintptr_t)id >> 4) % FUNCTION_CACHE;
    bool cached = !module && !self;
    int bits = (int)function->length;
    if (cached && id && js->functions[cell].id == id && js->functions[cell].bits == bits) return JS_DupValue(ctx, js->functions[cell].function);

    JSValue proto = JS_GetFunctionProto(ctx);
    JSValue value = JS_NewObjectProtoClass(ctx, proto, js->function_class);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(value)) return value;
    Function *f = js_mallocz(ctx, sizeof *f);
    if (f) f->function = H->keep(js->vm, function->as.slot);
    if (!f || !f->function) {
        js_free(ctx, f);
        JS_FreeValue(ctx, value);
        return f ? Js_ThrowHostError(js) : JS_EXCEPTION;
    }
    f->js = js;
    f->self = self;
    f->method = (bits & SCRIPT_METHOD) != 0;
    if (name && (bits & SCRIPT_FROM_ENGINE))
        for (int i = 0; script_api_results[i].name; i++)
            if (strcmp(script_api_results[i].name, name) == 0 && strcmp(script_api_results[i].module, module ? module : "") == 0) {
                f->results = script_api_results[i].results;
                f->object = script_api_results[i].object;
            }
    JS_SetOpaque(value, f);
    if (name) JS_DefinePropertyValueStr(ctx, value, "name", JS_NewString(ctx, name), JS_PROP_CONFIGURABLE);
    if (cached && id) {
        JS_FreeValue(ctx, js->functions[cell].function);
        js->functions[cell].id = id;
        js->functions[cell].bits = bits;
        js->functions[cell].function = JS_DupValue(ctx, value);
    }
    return value;
}

// ---------- Live objects ----------

static Live **live_bucket(Js *js, const void *id) { return &js->live[((uintptr_t)id >> 4) % LIVE_BUCKETS]; }

static void live_finalizer(JSRuntime *rt, JSValueConst value) {
    Js *js = JS_GetRuntimeOpaque(rt);
    Live *live = JS_GetOpaque(value, js->live_class);
    if (!live) return;
    Live **at = live_bucket(js, live->id);
    while (*at != live) at = &(*at)->next;
    *at = live->next;
    H->drop(js->vm, live->object);
    js_free_rt(rt, live);
}

static JSValue live_object(Js *js, const ScriptValue *v) {
    JSContext *ctx = js->ctx;
    const void *id = H->identity(js->vm, v->as.slot);
    Live **bucket = live_bucket(js, id);
    for (Live *l = *bucket; l; l = l->next) if (l->id == id) return JS_DupValue(ctx, l->value);
    JSValue value = JS_NewObjectClass(ctx, (int)js->live_class);
    if (JS_IsException(value)) return value;
    Live *live = js_mallocz(ctx, sizeof *live);
    if (live) live->object = H->keep(js->vm, v->as.slot);
    if (!live || !live->object) {
        js_free(ctx, live);
        JS_FreeValue(ctx, value);
        return live ? Js_ThrowHostError(js) : JS_EXCEPTION;
    }
    live->js = js;
    live->id = id;
    live->table = !v->length;
    live->value = value;
    live->next = *bucket;
    *bucket = live;
    JS_SetOpaque(value, live);
    return value;
}

// A list counts from 1 in the engine and from 0 here. What is a list: a table with an element 1.
// An empty one can become a list. Returns its length, -1 if it is no list.
static int list_length(const Live *live) {
    if (!live->table) return -1;
    ScriptVM *vm = live->js->vm;
    int mark = H->mark(vm), slot = H->slot_of(vm, live->object);
    int n = slot ? H->length(vm, slot) : -1;
    if (n == 0 && H->list_length(vm, slot) != 0) n = -1;
    H->reset(vm, mark);
    return n;
}

// The engine's key for a property. 1: in row; 0: a symbol; -1: an exception
static int live_key(Row *row, const Live *live, JSAtom atom) {
    uint32_t index;
    if (js_atom_index(atom, &index)) {
        int n = list_length(live);
        return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = (int64_t)index + (n >= 0 && index <= (uint32_t)n) }) ? 1 : -1;
    }
    JSValue name = JS_AtomToValue(row->ctx, atom);
    bool symbol = JS_IsSymbol(name);
    JS_FreeValue(row->ctx, name);
    return symbol ? 0 : add_key(row, atom) ? 1 : -1;
}

// method: set if it is a function of the object's class, not a field of its own
static JSValue live_read(JSContext *ctx, const Live *live, JSAtom atom, bool *method) {
    Js *js = live->js;
    Row row;
    Row_Begin(&row, ctx);
    JSValue result = JS_UNDEFINED;
    int key = live_key(&row, live, atom);
    *method = false;
    if (key < 0) result = JS_EXCEPTION;
    if (key > 0) {
        ScriptValue v;
        int mark = H->mark(js->vm);
        if (!H->get(js->vm, live->object, &row.values[0], &v)) result = Js_ThrowHostError(js);
        else if (v.kind == SCRIPT_FUNCTION) {
            *method = (v.length & SCRIPT_METHOD) != 0;
            // (cached by identity, so the name is that of the first use: only the engine's matter, which have one)
            const char *name = row.values[0].kind == SCRIPT_STRING ? row.values[0].as.string : NULL;
            result = Js_NewFunction(js, &v, NULL, name, 0);
        } else result = Js_FromHost(js, &v);
        H->reset(js->vm, mark);
    }
    Row_End(&row);
    return result;
}

static JSValue live_get(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst receiver) {
    (void)receiver;
    Js *js = js_of(ctx);
    const Live *live = JS_GetOpaque(obj, js->live_class);
    bool method;
    JSValue result = live_read(ctx, live, atom, &method);
    uint32_t index;
    if (!JS_IsUndefined(result) || js_atom_index(atom, &index)) return result;
    int n = list_length(live);
    if (n >= 0 && atom == js->length) return JS_NewInt32(ctx, n);
    if (n >= 0) {
        // A list has what arrays have. An empty table may be no list at all, so it has only what
        // makes it one: data.keys must not be a function there.
        bool has = n > 0;
        if (!has) {
            const char *name = JS_AtomToCString(ctx, atom);
            has = !name || strcmp(name, "push") == 0 || strcmp(name, "Symbol.iterator") == 0;
            if (!name) JS_FreeValue(ctx, JS_GetException(ctx));                  // a symbol
            JS_FreeCString(ctx, name);
        }
        if (has) result = JS_GetProperty(ctx, js->array_proto, atom);
        if (!JS_IsUndefined(result)) return result;
    }
    JSValue proto = JS_GetPrototype(ctx, obj);
    result = JS_GetProperty(ctx, proto, atom);
    JS_FreeValue(ctx, proto);
    return result;
}

static int live_write(JSContext *ctx, const Live *live, JSAtom atom, JSValueConst value) {
    Js *js = live->js;
    if (atom == js->length) {                                 // what Array's push and pop set
        int n = list_length(live);
        int64_t want;
        if (n >= 0) {
            if (JS_ToInt64(ctx, &want, value) < 0) return -1;
            for (ScriptValue nothing = { .kind = SCRIPT_NIL }; n > want && n > 0; n--) {
                ScriptValue key = { .kind = SCRIPT_INTEGER, .as.integer = n };
                if (!H->set(js->vm, live->object, &key, &nothing, 1)) { Js_ThrowHostError(js); return -1; }
            }
            return 1;
        }
    }
    Row row;
    Row_Begin(&row, ctx);
    int result = live_key(&row, live, atom);
    if (result == 0) JS_ThrowTypeError(ctx, "an object of the engine takes no symbols");
    if (result > 0 && Row_Add(&row, value) && !JS_HasException(ctx)) {
        ScriptValue key = row.values[0];
        if (!H->set(js->vm, live->object, &key, row.values + 1, row.count - 1)) { Js_ThrowHostError(js); result = -1; }
    } else result = -1;
    Row_End(&row);
    return result;
}

static int live_set(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst value, JSValueConst receiver, int flags) {
    (void)receiver; (void)flags;
    return live_write(ctx, JS_GetOpaque(obj, js_of(ctx)->live_class), atom, value);
}

static int live_define(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst value, JSValueConst getter, JSValueConst setter, int flags) {
    (void)getter; (void)setter;
    if (flags & (JS_PROP_HAS_GET | JS_PROP_HAS_SET)) { JS_ThrowTypeError(ctx, "an object of the engine takes no getters"); return -1; }
    if (!(flags & JS_PROP_HAS_VALUE)) return 1;
    return live_write(ctx, JS_GetOpaque(obj, js_of(ctx)->live_class), atom, value);
}

static int live_delete(JSContext *ctx, JSValueConst obj, JSAtom atom) {
    return live_write(ctx, JS_GetOpaque(obj, js_of(ctx)->live_class), atom, JS_UNDEFINED);
}

static int live_own(JSContext *ctx, JSPropertyDescriptor *desc, JSValueConst obj, JSAtom atom) {
    Js *js = js_of(ctx);
    const Live *live = JS_GetOpaque(obj, js->live_class);
    bool method;
    JSValue value = live_read(ctx, live, atom, &method);
    int flags = JS_PROP_C_W_E;
    if (JS_IsException(value)) return -1;
    if (JS_IsUndefined(value) && atom == js->length) {
        int n = list_length(live);
        if (n >= 0) { value = JS_NewInt32(ctx, n); flags = JS_PROP_WRITABLE; }
    }
    if (JS_IsUndefined(value) || method) { JS_FreeValue(ctx, value); return 0; }
    if (desc) { desc->flags = flags; desc->value = value; desc->getter = desc->setter = JS_UNDEFINED; }
    else JS_FreeValue(ctx, value);
    return 1;
}

static int live_has(JSContext *ctx, JSValueConst obj, JSAtom atom) {
    JSValue value = live_get(ctx, obj, atom, obj);
    if (JS_IsException(value)) return -1;
    bool has = !JS_IsUndefined(value);
    JS_FreeValue(ctx, value);
    return has;
}

static int live_names(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, JSValueConst obj) {
    Js *js = js_of(ctx);
    const Live *live = JS_GetOpaque(obj, js->live_class);
    int mark = H->mark(js->vm), slot = H->slot_of(js->vm, live->object), cursor = 0;
    int n = list_length(live);
    uint32_t cap = 0;
    ScriptValue key, value;
    *names = NULL;
    *count = 0;
    bool ok = slot != 0;
    while (ok && H->next(js->vm, slot, true, &cursor, &key, &value)) {
        if (key.kind == SCRIPT_OBJECT || key.kind == SCRIPT_FUNCTION) continue;  // no property can be called that
        if (key.kind == SCRIPT_INTEGER && key.as.integer >= 1 && key.as.integer <= n) key.as.integer--;
        if (*count == cap) {
            cap = cap ? cap * 2 : 16;
            JSPropertyEnum *more = js_realloc(ctx, *names, cap * sizeof *more);
            if (!more) { ok = false; break; }
            *names = more;
        }
        JSAtom atom = key_atom(js, &key);
        if (atom == JS_ATOM_NULL) { ok = false; break; }
        (*names)[(*count)++] = (JSPropertyEnum){ true, atom };
    }
    H->reset(js->vm, mark);
    if (ok) return 0;
    JS_FreePropertyEnum(ctx, *names, *count);
    *names = NULL;
    *count = 0;
    if (!JS_HasException(ctx)) Js_ThrowHostError(js);
    return -1;
}

static JSClassExoticMethods live_exotic = {
    .get_own_property = live_own, .get_own_property_names = live_names, .delete_property = live_delete,
    .define_own_property = live_define, .has_property = live_has, .get_property = live_get, .set_property = live_set,
};

// ---------- Opening ----------

static JSValue module_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv, int magic, JSValueConst *data) {
    (void)self; (void)argc; (void)argv; (void)magic;
    JSAtom atom = JS_ValueToAtom(ctx, data[1]);
    JSValue value = JS_GetProperty(ctx, data[0], atom);
    JS_FreeAtom(ctx, atom);
    return value;
}

// A module of the engine as a plain object: its functions are looked up once, now, which makes
// calls as fast as any. A field that is no function or constant is read when it is asked for.
static bool open_module(Js *js, JSValueConst global, const char *name) {
    JSContext *ctx = js->ctx;
    int mark = H->mark(js->vm), cursor = 0;
    ScriptValue table, key, value;
    JSValue module = JS_NewObject(ctx);
    bool ok = H->global(js->vm, name, &table) && !JS_IsException(module);
    if (ok && table.kind == SCRIPT_OBJECT) {
        while (ok && H->next(js->vm, table.as.slot, true, &cursor, &key, &value)) {
            if (key.kind != SCRIPT_STRING || (key.as.string[0] == '_' && value.kind != SCRIPT_INTEGER)) continue;
            if (value.kind == SCRIPT_FUNCTION) {
                JSValue f = Js_NewFunction(js, &value, name, key.as.string, 0);
                ok = !JS_IsException(f) && JS_SetPropertyStr(ctx, module, key.as.string, f) >= 0;
            } else if (value.kind == SCRIPT_OBJECT) {
                JSValue data[2] = { live_object(js, &table), JS_NewString(ctx, key.as.string) };
                JSAtom atom = JS_NewAtom(ctx, key.as.string);
                ok = JS_DefinePropertyGetSet(ctx, module, atom, JS_NewCFunctionData(ctx, module_get, 0, 0, 2, data), JS_UNDEFINED, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE) >= 0;
                JS_FreeAtom(ctx, atom);
                JS_FreeValue(ctx, data[0]);
                JS_FreeValue(ctx, data[1]);
            } else ok = JS_SetPropertyStr(ctx, module, key.as.string, Js_FromHost(js, &value)) >= 0;
        }
        ok = ok && JS_SetPropertyStr(ctx, global, name, JS_DupValue(ctx, module)) >= 0;
    }
    H->reset(js->vm, mark);
    JS_FreeValue(ctx, module);
    return ok;
}

bool Js_OpenValues(Js *js) {
    JSContext *ctx = js->ctx;
    js->held.prev = js->held.next = &js->held;
    js->length = JS_NewAtom(ctx, "length");
    for (int i = 0; i < FUNCTION_CACHE; i++) js->functions[i].function = JS_UNDEFINED;
    JSClassDef live = { .class_name = "EngineObject", .finalizer = live_finalizer, .exotic = &live_exotic };
    JSClassDef function = { .class_name = "EngineFunction", .finalizer = function_finalizer, .call = function_call };
    JS_NewClassID(js->rt, &js->live_class);
    JS_NewClassID(js->rt, &js->function_class);
    if (JS_NewClass(js->rt, js->live_class, &live) < 0 || JS_NewClass(js->rt, js->function_class, &function) < 0) return false;
    JS_SetClassProto(ctx, js->live_class, JS_NewObject(ctx));
    JSValue global = JS_GetGlobalObject(ctx), array = JS_GetPropertyStr(ctx, global, "Array");
    js->array_proto = JS_GetPropertyStr(ctx, array, "prototype");
    JS_FreeValue(ctx, array);

    bool ok = true;
    for (int i = 0; ok && script_api_modules[i]; i++) ok = open_module(js, global, script_api_modules[i]);
    int mark = H->mark(js->vm);
    ScriptValue v;
    for (int i = 0; ok && script_api_globals[i]; i++) {
        ok = H->global(js->vm, script_api_globals[i], &v);
        if (ok && v.kind == SCRIPT_FUNCTION)
            ok = JS_SetPropertyStr(ctx, global, script_api_globals[i], Js_NewFunction(js, &v, "", script_api_globals[i], 0)) >= 0;
    }
    // The world: its functions, called on it
    js->world = JS_NewObject(ctx);
    if (ok && (ok = H->global(js->vm, "world", &v))) {
        js->world_object = H->keep(js->vm, v.as.slot);
        for (int i = 0; ok && script_api_world[i]; i++) {
            const char *name = script_api_world[i];
            ScriptValue key = { .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) }, f;
            ok = H->get(js->vm, js->world_object, &key, &f) && f.kind == SCRIPT_FUNCTION &&
                 JS_SetPropertyStr(ctx, js->world, name, Js_NewFunction(js, &f, "", name, js->world_object)) >= 0;
        }
        ok = ok && Js_OpenWorld(js) && JS_SetPropertyStr(ctx, global, "world", JS_DupValue(ctx, js->world)) >= 0;
    }
    // Everything Lua has, for what Lua scripts and the game's own C code add: Lua.some_table.some_function()
    ok = ok && H->global(js->vm, "_G", &v) && JS_SetPropertyStr(ctx, global, "Lua", Js_FromHost(js, &v)) >= 0;
    H->reset(js->vm, mark);
    JS_FreeValue(ctx, global);
    return ok;
}

void Js_CloseValues(Js *js) {
    JS_FreeAtom(js->ctx, js->length);
    JS_FreeValue(js->ctx, js->array_proto);
    JS_FreeValue(js->ctx, js->world);
    H->drop(js->vm, js->world_object);
    for (int i = 0; i < FUNCTION_CACHE; i++) {
        JSValue f = js->functions[i].function;
        js->functions[i].id = NULL;
        js->functions[i].function = JS_UNDEFINED;
        JS_FreeValue(js->ctx, f);
    }
    while (js->held.next != &js->held) {                     // the engine finds them gone (ScriptVM_Destroy)
        Held *h = js->held.next;
        js->held.next = h->next;
        h->next->prev = &js->held;
        JS_FreeValue(js->ctx, h->function);
        free(h);
    }
}
