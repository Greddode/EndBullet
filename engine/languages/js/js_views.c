// Components in JavaScript. world.get gives a view: an object whose properties are the component's
// fields, in place. Every read and write goes to the component itself.
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { ScriptView view; const ViewNames *names; } View;          // names: NULL for an array

ScriptView *Js_GetView(Js *js, JSValueConst value) {
    View *v = JS_GetOpaque(value, js->view_class);
    return v ? &v->view : NULL;
}

// The property names of a kind of view, made once. Types are never freed, so their address tells
// them apart; vectors and colors go by their names' address, which there is one of.
static const ViewNames *names_of(Js *js, const ScriptView *view) {
    if (view->kind == SCRIPT_VIEW_ARRAY) return NULL;
    int count = H->view_count(view);
    const void *key = view->kind == SCRIPT_VIEW_STRUCT ? (const void *)view->type : H->view_name(view, 0);
    for (int i = 0; i < js->view_names_count; i++) if (js->view_names[i].key == key && js->view_names[i].count == count) return &js->view_names[i];
    if (js->view_names_count == 512) return NULL;
    ViewNames *n = &js->view_names[js->view_names_count];
    n->names = js_malloc(js->ctx, (size_t)(count ? count : 1) * sizeof(JSAtom));
    if (!n->names) return NULL;
    n->key = key;
    n->count = count;
    for (int i = 0; i < count; i++) n->names[i] = JS_NewAtom(js->ctx, H->view_name(view, i));
    js->view_names_count++;
    return n;
}

JSValue Js_NewView(Js *js, const ScriptView *view) {
    JSContext *ctx = js->ctx;
    const ViewNames *names = names_of(js, view);
    if (!names && view->kind != SCRIPT_VIEW_ARRAY) return JS_ThrowOutOfMemory(ctx);
    JSValue value = view->kind == SCRIPT_VIEW_ARRAY ? JS_NewObjectProtoClass(ctx, js->array_proto, js->view_class) : JS_NewObjectClass(ctx, (int)js->view_class);
    if (JS_IsException(value)) return value;
    View *v = js_malloc(ctx, sizeof *v);
    if (!v) { JS_FreeValue(ctx, value); return JS_EXCEPTION; }
    v->view = *view;
    v->names = names;
    JS_SetOpaque(value, v);
    return value;
}

static void view_finalizer(JSRuntime *rt, JSValueConst value) {
    js_free_rt(rt, JS_GetOpaque(value, ((Js *)JS_GetRuntimeOpaque(rt))->view_class));
}

// Which part a property is, or -1
static int part_of(const View *v, JSAtom atom) {
    if (!v->names) {
        uint32_t i;
        return js_atom_index(atom, &i) && i < (uint32_t)H->view_count(&v->view) ? (int)i : -1;
    }
    for (int i = 0; i < v->names->count; i++) if (v->names->names[i] == atom) return i;
    return -1;
}

static JSValue read_part(Js *js, View *v, int part) {
    ScriptValue value;
    ScriptView sub;
    switch (H->view_get(js->vm, &v->view, part, &value, &sub)) {
    case 1:  return Js_FromHost(js, &value);
    case 2:  return Js_NewView(js, &sub);
    default: return Js_ThrowHostError(js);
    }
}

// ---------- Writing ----------

static const char *view_label(const ScriptView *v) { return v->field ? v->field->name : v->type->name; }

static bool assign_part(Js *js, ScriptView *view, int part, JSValueConst value);

// Every part the value has; the others stay as they are
static bool assign_view(Js *js, ScriptView *view, JSValueConst value) {
    JSContext *ctx = js->ctx;
    int count = H->view_count(view);
    bool list = JS_IsArray(value);
    if (!JS_IsObject(value) || JS_IsFunction(ctx, value)) {
        JS_ThrowTypeError(ctx, "%s: expected %s", view_label(view), view->kind == SCRIPT_VIEW_ARRAY ? "an array" : "an object with its parts");
        return false;
    }
    if (view->kind == SCRIPT_VIEW_STRUCT) {
        const ScriptView *from = Js_GetView(js, value);
        const ViewNames *names = names_of(js, view);
        JSPropertyEnum *given;
        uint32_t given_count;
        if (!names || JS_GetOwnPropertyNames(ctx, &given, &given_count, value, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) return false;
        bool ok = true;
        for (uint32_t i = 0; ok && i < given_count; i++) {
            int part = 0;
            while (part < count && names->names[part] != given[i].atom) part++;
            if (part == count) {
                const char *name = JS_AtomToCString(ctx, given[i].atom);
                JS_ThrowTypeError(ctx, "%s has no field '%s'", view->type->name, name ? name : "?");
                JS_FreeCString(ctx, name);
                ok = false;
                break;
            }
            if (from && (view->type->fields[part].flags & FIELD_READONLY)) continue;       // a copy of a whole component
            JSValue item = JS_GetProperty(ctx, value, given[i].atom);
            ok = !JS_IsException(item) && (JS_IsUndefined(item) || assign_part(js, view, part, item));
            JS_FreeValue(ctx, item);
        }
        JS_FreePropertyEnum(ctx, given, given_count);
        return ok;
    }
    // All are read before any is written: nothing is half set if one is not a number, and
    // the value may be a view of this very vector
    JSValue few[4], *items = count <= 4 ? few : js_malloc(ctx, (size_t)count * sizeof *items);
    if (!items) return false;
    int read = 0;
    bool ok = true;
    for (; ok && read < count; read++) {
        const char *name = H->view_name(view, read);
        items[read] = list || !name ? JS_GetPropertyUint32(ctx, value, (uint32_t)read) : JS_GetPropertyStr(ctx, value, name);
        ok = !JS_IsException(items[read]);
        if (ok && name && !JS_IsUndefined(items[read]) && !JS_IsNumber(items[read])) {
            JS_ThrowTypeError(ctx, "%s.%s: expected a number", view_label(view), name);
            ok = false;
        }
    }
    for (int i = 0; ok && i < count; i++) if (!JS_IsUndefined(items[i])) ok = assign_part(js, view, i, items[i]);
    for (int i = 0; i < read; i++) JS_FreeValue(ctx, items[i]);
    if (items != few) js_free(ctx, items);
    return ok;
}

static bool assign_part(Js *js, ScriptView *view, int part, JSValueConst value) {
    ScriptValue v = { .kind = SCRIPT_TABLE };
    if (view->kind != SCRIPT_VIEW_VALUE) {
        ScriptValue now;
        ScriptView sub;
        int got = H->view_get(js->vm, view, part, &now, &sub);
        if (got == 0) { Js_ThrowHostError(js); return false; }
        if (got == 2) {
            if (view->kind == SCRIPT_VIEW_STRUCT && (view->type->fields[part].flags & FIELD_READONLY)) {
                JS_ThrowTypeError(js->ctx, "%s.%s is read-only", view->type->name, view->type->fields[part].name);
                return false;
            }
            return assign_view(js, &sub, value);
        }
    }
    Row row;
    Row_Begin(&row, js->ctx);
    bool ok = JS_IsObject(value) || Row_Add(&row, value);
    if (ok && row.count) v = row.values[0];
    if (ok && !H->view_set(js->vm, view, part, &v)) { Js_ThrowHostError(js); ok = false; }
    Row_End(&row);
    return ok;
}

// ---------- As an object ----------

static JSValue view_read(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst receiver) {
    (void)receiver;
    Js *js = js_of(ctx);
    View *v = JS_GetOpaque(obj, js->view_class);
    int part = part_of(v, atom);
    if (part >= 0) return read_part(js, v, part);
    if (!v->names && atom == js->length) return JS_NewInt32(ctx, H->view_count(&v->view));
    JSValue proto = JS_GetPrototype(ctx, obj), value = JS_GetProperty(ctx, proto, atom);
    JS_FreeValue(ctx, proto);
    return value;
}

static int view_write(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst value, JSValueConst receiver, int flags) {
    (void)receiver; (void)flags;
    Js *js = js_of(ctx);
    View *v = JS_GetOpaque(obj, js->view_class);
    int part = part_of(v, atom);
    if (part >= 0) return assign_part(js, &v->view, part, value) ? 1 : -1;
    const char *name = JS_AtomToCString(ctx, atom);
    JS_ThrowTypeError(ctx, "%s has no field '%s'", view_label(&v->view), name ? name : "?");
    JS_FreeCString(ctx, name);
    return -1;
}

static int view_define(JSContext *ctx, JSValueConst obj, JSAtom atom, JSValueConst value, JSValueConst getter, JSValueConst setter, int flags) {
    (void)getter; (void)setter;
    if (!(flags & JS_PROP_HAS_VALUE)) { JS_ThrowTypeError(ctx, "a component's fields cannot be redefined"); return -1; }
    return view_write(ctx, obj, atom, value, obj, flags);
}

static int view_delete(JSContext *ctx, JSValueConst obj, JSAtom atom) {
    const View *v = JS_GetOpaque(obj, js_of(ctx)->view_class);
    if (part_of(v, atom) < 0) return 1;
    JS_ThrowTypeError(ctx, "a component's fields cannot be deleted");
    return -1;
}

static int view_own(JSContext *ctx, JSPropertyDescriptor *desc, JSValueConst obj, JSAtom atom) {
    Js *js = js_of(ctx);
    View *v = JS_GetOpaque(obj, js->view_class);
    int part = part_of(v, atom);
    bool length = part < 0 && !v->names && atom == js->length;
    if (part < 0 && !length) return 0;
    if (!desc) return 1;
    JSValue value = length ? JS_NewInt32(ctx, H->view_count(&v->view)) : read_part(js, v, part);
    if (JS_IsException(value)) return -1;
    desc->flags = length ? 0 : JS_PROP_C_W_E;
    if (length) desc->flags = JS_PROP_CONFIGURABLE;
    desc->value = value;
    desc->getter = desc->setter = JS_UNDEFINED;
    return 1;
}

static int view_has(JSContext *ctx, JSValueConst obj, JSAtom atom) {
    Js *js = js_of(ctx);
    const View *v = JS_GetOpaque(obj, js->view_class);
    if (part_of(v, atom) >= 0 || (!v->names && atom == js->length)) return 1;
    JSValue proto = JS_GetPrototype(ctx, obj);
    int has = JS_HasProperty(ctx, proto, atom);
    JS_FreeValue(ctx, proto);
    return has;
}

static int view_own_names(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, JSValueConst obj) {
    const View *v = JS_GetOpaque(obj, js_of(ctx)->view_class);
    int n = H->view_count(&v->view);
    JSPropertyEnum *list = js_malloc(ctx, (size_t)(n ? n : 1) * sizeof *list);
    if (!list) return -1;
    for (int i = 0; i < n; i++) list[i] = (JSPropertyEnum){ true, v->names ? JS_DupAtom(ctx, v->names->names[i]) : JS_NewAtomUInt32(ctx, (uint32_t)i) };
    *names = list;
    *count = (uint32_t)n;
    return 0;
}

static JSClassExoticMethods view_exotic = {
    .get_own_property = view_own, .get_own_property_names = view_own_names, .delete_property = view_delete,
    .define_own_property = view_define, .has_property = view_has, .get_property = view_read, .set_property = view_write,
};

// "Transform (entity 5)"
static JSValue view_to_string(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const View *v = JS_GetOpaque2(ctx, self, js_of(ctx)->view_class);
    if (!v) return JS_EXCEPTION;
    char text[256];
    snprintf(text, sizeof text, "%s (entity %u)", view_label(&v->view), (unsigned)v->view.entity);
    return JS_NewString(ctx, text);
}

// ---------- The world ----------

// 1: *out is the entity's component; 0: it has none; -1: an exception
static int find_view(Js *js, Entity entity, JSValueConst type, ScriptView *out) {
    JSContext *ctx = js->ctx;
    if (!JS_IsString(type)) { JS_ThrowTypeError(ctx, "expected the name of a component type"); return -1; }
    JSAtom atom = JS_ValueToAtom(ctx, type);
    if (atom == JS_ATOM_NULL) return -1;
    ComponentEntry *entry = &js->components[atom % COMPONENT_CACHE];      // names are only looked up once
    int found;
    if (entry->type == atom) {
        *out = entry->view;
        found = H->view_of(js->vm, out, entity);
    } else {
        const char *name = JS_AtomToCString(ctx, atom);
        found = name ? H->view(js->vm, entity, name, out) : -1;
        if (name && found < 0) Js_ThrowHostError(js);
        JS_FreeCString(ctx, name);
        if (found > 0) {
            JS_FreeAtom(ctx, entry->type);
            entry->type = JS_DupAtom(ctx, atom);
            entry->view = *out;
        }
    }
    JS_FreeAtom(ctx, atom);
    return found;
}

static JSValue world_get(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc;
    Entity entity;
    ScriptView view;
    if (!Js_ToEntity(ctx, argv[0], &entity)) return JS_EXCEPTION;
    int found = find_view(js_of(ctx), entity, argv[1], &view);
    return found < 0 ? JS_EXCEPTION : found ? Js_NewView(js_of(ctx), &view) : JS_UNDEFINED;
}

static JSValue world_has(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self; (void)argc;
    Entity entity;
    ScriptView view;
    if (!Js_ToEntity(ctx, argv[0], &entity)) return JS_EXCEPTION;
    int found = find_view(js_of(ctx), entity, argv[1], &view);
    return found < 0 ? JS_EXCEPTION : JS_NewBool(ctx, found);
}

static JSValue world_add(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self;
    Js *js = js_of(ctx);
    Entity entity;
    ScriptView view;
    if (!Js_ToEntity(ctx, argv[0], &entity)) return JS_EXCEPTION;
    const char *name = JS_ToCString(ctx, argv[1]);
    if (!name) return JS_EXCEPTION;
    bool ok = H->add_component(js->vm, entity, name) && H->view(js->vm, entity, name, &view) > 0;
    JS_FreeCString(ctx, name);
    if (!ok) return Js_ThrowHostError(js);
    if (argc > 2 && !JS_IsUndefined(argv[2]) && !JS_IsNull(argv[2]) && !assign_view(js, &view, argv[2])) return JS_EXCEPTION;
    return Js_NewView(js, &view);
}

// world.each("Transform", "Spin"): the entities are listed when the loop starts and each is
// checked again when its turn comes, so the loop may create, destroy, add and remove freely
#define EACH_MAX 8
typedef struct { Entity *entities; int count, at, type_count; ScriptView views[EACH_MAX]; } Each;

static void each_finalizer(JSRuntime *rt, JSValueConst value) {
    Each *each = JS_GetOpaque(value, ((Js *)JS_GetRuntimeOpaque(rt))->each_class);
    if (!each) return;
    H->free_entities(each->entities);
    js_free_rt(rt, each);
}

static JSValue each_next(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv, int *done, int magic) {
    (void)argc; (void)argv; (void)magic;
    Js *js = js_of(ctx);
    Each *each = JS_GetOpaque2(ctx, self, js->each_class);
    *done = 0;
    if (!each) return JS_EXCEPTION;
    while (each->at < each->count) {
        Entity entity = each->entities[each->at++];
        bool all = true;
        for (int i = 0; all && i < each->type_count; i++) all = H->view_of(js->vm, &each->views[i], entity);
        if (!all) continue;
        JSValue row = JS_NewArray(ctx);
        bool ok = !JS_IsException(row) && JS_SetPropertyUint32(ctx, row, 0, JS_NewInt64(ctx, entity)) >= 0;
        for (int i = 0; ok && i < each->type_count; i++) {
            JSValue view = Js_NewView(js, &each->views[i]);
            ok = !JS_IsException(view) && JS_SetPropertyUint32(ctx, row, (uint32_t)i + 1, view) >= 0;
        }
        if (ok) return row;
        JS_FreeValue(ctx, row);
        return JS_EXCEPTION;
    }
    *done = 1;
    return JS_UNDEFINED;
}

static JSValue each_iterator(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return JS_DupValue(ctx, self);
}

static JSValue world_each(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    (void)self;
    Js *js = js_of(ctx);
    if (argc < 1 || argc > EACH_MAX) return JS_ThrowTypeError(ctx, "world.each takes 1 to %d type names", EACH_MAX);
    const char *names[EACH_MAX];
    int n = 0;
    while (n < argc && (names[n] = JS_ToCString(ctx, argv[n]))) n++;
    Each *each = n == argc ? js_mallocz(ctx, sizeof *each) : NULL;
    JSValue result = JS_EXCEPTION;
    if (each) {
        each->type_count = n;
        each->count = H->entities(js->vm, names, n, &each->entities);
        bool ok = each->count >= 0;
        for (int i = 0; ok && each->count && i < n; i++) ok = H->view(js->vm, each->entities[0], names[i], &each->views[i]) > 0;
        if (!ok) Js_ThrowHostError(js);
        else result = JS_NewObjectClass(ctx, (int)js->each_class);
        if (JS_IsException(result)) { H->free_entities(each->entities); js_free(ctx, each); }
        else JS_SetOpaque(result, each);
    }
    for (int i = 0; i < n; i++) JS_FreeCString(ctx, names[i]);
    return result;
}

// ---------- Opening ----------

static const JSCFunctionListEntry view_methods[] = { JS_CFUNC_DEF("toString", 0, view_to_string) };
static const JSCFunctionListEntry each_methods[] = { JS_ITERATOR_NEXT_DEF("next", 0, each_next, 0), JS_CFUNC_DEF("[Symbol.iterator]", 0, each_iterator) };

bool Js_OpenViews(Js *js) {
    JSContext *ctx = js->ctx;
    js->view_names = calloc(512, sizeof *js->view_names);     // (never moves: views point into it)
    if (!js->view_names) return false;
    JSClassDef view = { .class_name = "Component", .finalizer = view_finalizer, .exotic = &view_exotic };
    JSClassDef each = { .class_name = "EntityIterator", .finalizer = each_finalizer };
    JS_NewClassID(js->rt, &js->view_class);
    JS_NewClassID(js->rt, &js->each_class);
    if (JS_NewClass(js->rt, js->view_class, &view) < 0 || JS_NewClass(js->rt, js->each_class, &each) < 0) return false;
    JSValue proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, proto, view_methods, 1);
    JS_SetClassProto(ctx, js->view_class, proto);
    proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, proto, each_methods, 2);
    JS_SetClassProto(ctx, js->each_class, proto);
    return true;
}

// The functions of the world that work with views, over the ones Lua has
bool Js_OpenWorld(Js *js) {
    static const struct { const char *name; JSCFunction *function; int params; } functions[] = {
        { "get", world_get, 2 }, { "has", world_has, 2 }, { "add", world_add, 3 }, { "each", world_each, 1 },
    };
    bool ok = true;
    for (int i = 0; ok && i < 4; i++)
        ok = JS_SetPropertyStr(js->ctx, js->world, functions[i].name, JS_NewCFunction(js->ctx, functions[i].function, functions[i].name, functions[i].params)) >= 0;
    return ok;
}

void Js_CloseViews(Js *js) {
    for (int i = 0; i < js->view_names_count; i++) {
        for (int k = 0; k < js->view_names[i].count; k++) JS_FreeAtom(js->ctx, js->view_names[i].names[k]);
        js_free(js->ctx, js->view_names[i].names);
    }
    js->view_names_count = 0;
    for (int i = 0; i < COMPONENT_CACHE; i++) { JS_FreeAtom(js->ctx, js->components[i].type); js->components[i].type = JS_ATOM_NULL; }
}
