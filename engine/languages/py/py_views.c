// Components in Python. world.get gives an object whose attributes are the component's fields, in place:
// every read and write goes to the component itself.
#include "py.h"
#include "pocketpy/common/sstream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { ScriptView view; const ViewNames *names; } View;          // names: NULL for a list

ScriptView *Py_GetView(Py *py, py_Ref value) {
    return value->type == py->component || value->type == py->component_list ? &((View *)py_touserdata(value))->view : NULL;
}

// The names of a type's fields, made once. Types are never freed, so their address tells them apart.
static const ViewNames *names_of(Py *py, const ScriptView *view) {
    int count = H->view_count(view);
    for (int i = 0; i < py->view_names_count; i++) if (py->view_names[i].key == view->type && py->view_names[i].count == count) return &py->view_names[i];
    if (py->view_names_count == 512) return NULL;
    ViewNames *n = &py->view_names[py->view_names_count];
    n->names = malloc((size_t)(count ? count : 1) * sizeof *n->names);
    if (!n->names) return NULL;
    n->key = view->type;
    n->count = count;
    for (int i = 0; i < count; i++) n->names[i] = py_name(H->view_name(view, i));
    py->view_names_count++;
    return n;
}

static bool new_view(Py *py, const ScriptView *view, py_OutRef out) {
    if (view->kind == SCRIPT_VIEW_VALUE) { Py_NewVectorView(py, view, out); return true; }
    bool list = view->kind == SCRIPT_VIEW_ARRAY;
    const ViewNames *names = list ? NULL : names_of(py, view);
    if (!list && !names) return Py_Throw(py, "not enough memory");
    View *v = py_newobject(out, list ? py->component_list : py->component, 0, sizeof *v);
    v->view = *view;
    v->names = names;
    return true;
}

bool Py_ReadPart(Py *py, ScriptView *view, int part, py_OutRef out) {
    ScriptValue value;
    ScriptView sub;
    switch (H->view_get(py->vm, view, part, &value, &sub)) {
    case 1:  return Py_FromHost(py, &value, false, out);
    case 2:  return new_view(py, &sub, out);
    default: return Py_ThrowHostError(py);
    }
}

// ---------- Writing ----------

static const char *view_label(const ScriptView *v) { return v->field ? v->field->name : v->type->name; }

static bool assign_part(Py *py, ScriptView *view, int part, py_Ref value);

typedef struct { Py *py; ScriptView *view; const ViewNames *names; } Assigning;

static bool assign_named(py_Ref key, py_Ref value, void *ctx) {
    const Assigning *a = ctx;
    if (!py_checkstr(key)) return false;
    py_Name name = py_namev(py_tosv(key));
    for (int i = 0; i < a->names->count; i++) if (a->names->names[i] == name) return py_isnone(value) || assign_part(a->py, a->view, i, value);
    return py_exception(tp_AttributeError, "%s has no field '%n'", a->view->type->name, name);
}

// Every part the value has; the others stay as they are
static bool assign_view(Py *py, ScriptView *view, py_Ref value) {
    int count = H->view_count(view);
    if (view->kind == SCRIPT_VIEW_VALUE) {
        // All are read before any is written: nothing is half set if one is not a number, and the value
        // may be this very vector
        double parts[4];
        int given, kind = view->value_kind == FIELD_VEC2 ? VECTOR2 : view->value_kind == FIELD_VEC3 ? VECTOR3 : view->value_kind == FIELD_VEC4 ? VECTOR4 :
                          view->value_kind == FIELD_QUAT ? QUATERNION : COLOR;
        if (!Py_ReadParts(py, value, kind, view_label(view), parts, &given)) return false;
        for (int i = 0; i < count; i++)
            if ((given >> i & 1) && !H->view_set(py->vm, view, i, &(ScriptValue){ .kind = SCRIPT_NUMBER, .as.number = parts[i] })) return Py_ThrowHostError(py);
        return true;
    }
    if (view->kind == SCRIPT_VIEW_STRUCT) {
        const ViewNames *names = names_of(py, view);
        if (!names) return Py_Throw(py, "not enough memory");
        ScriptView *from = Py_GetView(py, value);
        if (from && from->kind == SCRIPT_VIEW_STRUCT) {       // a copy of a whole component
            const ViewNames *theirs = names_of(py, from);
            for (int i = 0; theirs && i < theirs->count; i++) {
                py_TValue item, key = *py_name2ref(theirs->names[i]);
                if (from->type == view->type && (view->type->fields[i].flags & FIELD_READONLY)) continue;
                if (!Py_ReadPart(py, from, i, &item) || !assign_named(&key, &item, &(Assigning){ py, view, names })) return false;
            }
            return true;
        }
        if (!py_isinstance(value, tp_dict)) return TypeError("%s: expected a dict with its fields, not '%t'", view_label(view), value->type);
        return py_dict_apply(value, assign_named, &(Assigning){ py, view, names });
    }
    // A list. Its items may be this very list's, so that they are copied first.
    py_StackRef items = py_pushtmp();
    ScriptView *from = Py_GetView(py, value);
    if (from && from->kind == SCRIPT_VIEW_ARRAY) {
        py_newlist(items);
        for (int i = 0; i < H->view_count(from); i++) {
            py_TValue item;
            if (!Py_ReadPart(py, from, i, &item)) return false;
            py_list_append(items, &item);
        }
    } else *items = *value;
    if (items->type != tp_list && items->type != tp_tuple) return TypeError("%s: expected a list, not '%t'", view_label(view), value->type);
    int given = items->type == tp_list ? py_list_len(items) : py_tuple_len(items);
    if (given > count) return ValueError("%s has room for %d, not %d", view_label(view), count, given);
    for (int i = 0; i < given; i++) {
        py_Ref item = items->type == tp_list ? py_list_getitem(items, i) : py_tuple_getitem(items, i);
        if (!py_isnone(item) && !assign_part(py, view, i, item)) return false;
    }
    py_pop();
    return true;
}

static bool assign_part(Py *py, ScriptView *view, int part, py_Ref value) {
    ScriptValue now;
    ScriptView sub;
    int got = H->view_get(py->vm, view, part, &now, &sub);
    if (got == 0) return Py_ThrowHostError(py);
    if (got == 2) {
        if (view->kind == SCRIPT_VIEW_STRUCT && (view->type->fields[part].flags & FIELD_READONLY))
            return Py_Throw(py, "%s.%s is read-only", view->type->name, view->type->fields[part].name);
        return assign_view(py, &sub, value);
    }
    ScriptValue v = { .kind = SCRIPT_TABLE };                 // which the engine says is wrong
    switch (value->type) {
    case tp_NoneType: v.kind = SCRIPT_NIL; break;
    case tp_bool:  v.kind = SCRIPT_BOOL; v.as.boolean = py_tobool(value); break;
    case tp_int:   v.kind = SCRIPT_INTEGER; v.as.integer = py_toint(value); break;
    case tp_float: v.kind = SCRIPT_NUMBER; v.as.number = py_tofloat(value); break;
    case tp_str:   { c11_sv s = py_tosv(value); v.kind = SCRIPT_STRING; v.as.string = s.data; v.length = (size_t)s.size; break; }
    default: break;
    }
    return H->view_set(py->vm, view, part, &v) || Py_ThrowHostError(py);
}

// ---------- As an object ----------

static int part_of(const View *v, py_Name name) {
    for (int i = 0; i < v->names->count; i++) if (v->names->names[i] == name) return i;
    return -1;
}

static bool component_getattribute(py_Ref self, py_Name name) {
    View *v = py_touserdata(self);
    int part = part_of(v, name);
    if (part >= 0) {
        py_TValue value;
        if (!Py_ReadPart(py_of(), &v->view, part, &value)) return false;
        py_assign(py_retval(), &value);
        return true;
    }
    py_Ref of_class = py_name2str(name)[0] == '_' ? py_tpfindname(self->type, name) : NULL;
    if (!of_class) return py_exception(tp_AttributeError, "%s has no field '%n'", view_label(&v->view), name);
    if (of_class->type == tp_property) return py_call(py_getslot(of_class, 0), 1, self);
    if (of_class->type == tp_nativefunc) py_newboundmethod(py_retval(), self, of_class);
    else py_assign(py_retval(), of_class);
    return true;
}

static bool component_setattribute(py_Ref self, py_Name name, py_Ref value) {
    View *v = py_touserdata(self);
    int part = part_of(v, name);
    if (part >= 0) return assign_part(py_of(), &v->view, part, value);
    return py_exception(tp_AttributeError, "%s has no field '%n'", view_label(&v->view), name);
}

static bool component_delattribute(py_Ref self, py_Name name) { (void)self; (void)name; return TypeError("a component's fields cannot be deleted"); }

// Transform(position=Vector3(0, 1, 0), ...)
static bool component_repr(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    View *v = py_touserdata(argv);
    py_StackRef texts = py_pushtmp();
    py_newlist(texts);
    for (int i = 0; i < v->names->count; i++) {
        py_StackRef part = py_pushtmp();
        py_newnone(part);
        if (!Py_ReadPart(py_of(), &v->view, i, part) || !py_repr(part)) return false;
        py_assign(part, py_retval());
        py_newfstr(py_list_emplace(texts), "%n=%s", v->names->names[i], py_tostr(part));
        py_pop();
    }
    c11_sbuf text;
    c11_sbuf__ctor(&text);
    c11_sbuf__write_cstr(&text, view_label(&v->view));
    c11_sbuf__write_char(&text, '(');
    for (int i = 0; i < py_list_len(texts); i++) {
        if (i) c11_sbuf__write_cstr(&text, ", ");
        c11_sbuf__write_sv(&text, py_tosv(py_list_getitem(texts, i)));
    }
    c11_sbuf__write_char(&text, ')');
    c11_sbuf__py_submit(&text, py_retval());
    py_pop();
    return true;
}

// ---------- Lists in components ----------

static bool to_list(Py *py, py_Ref self, py_OutRef out) {
    View *v = py_touserdata(self);
    py_newlist(out);
    for (int i = 0; i < H->view_count(&v->view); i++) {
        py_TValue item;
        if (!Py_ReadPart(py, &v->view, i, &item)) return false;
        py_list_append(out, &item);
    }
    return true;
}

static bool list_index(const View *v, py_Ref key, int *i) {
    if (!py_checkint(key)) return false;
    int count = H->view_count(&v->view);
    py_i64 n = py_toint(key);
    if (n < 0) n += count;
    if (n < 0 || n >= count) return IndexError("%s has %d elements", view_label(&v->view), count);
    *i = (int)n;
    return true;
}

static bool list_getitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    View *v = py_touserdata(argv);
    int i = 0;
    if (argv[1].type == tp_slice) {
        py_StackRef list = py_pushtmp();
        py_newnone(list);
        if (!to_list(py_of(), argv, list) || !py_getitem(list, &argv[1])) return false;
        py_pop();
        return true;
    }
    py_TValue value;
    if (!list_index(v, &argv[1], &i) || !Py_ReadPart(py_of(), &v->view, i, &value)) return false;
    py_assign(py_retval(), &value);
    return true;
}

static bool list_setitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(3);
    View *v = py_touserdata(argv);
    int i = 0;
    if (!list_index(v, &argv[1], &i) || !assign_part(py_of(), &v->view, i, &argv[2])) return false;
    py_newnone(py_retval());
    return true;
}

static bool list_len(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_newint(py_retval(), H->view_count(&((View *)py_touserdata(argv))->view));
    return true;
}

// What else a list does, on a copy
static bool on_copy(int argc, py_Ref argv, py_Name method) {
    py_push(&argv[0]);
    if (!to_list(py_of(), argv, py_peek(-1))) return false;
    for (int i = 1; i < argc; i++) {
        py_push(&argv[i]);
        if (argv[i].type == py_of()->component_list && !to_list(py_of(), &argv[i], py_peek(-1))) return false;
    }
    if (!py_call(py_tpfindmagic(tp_list, method), argc, py_peek(-argc))) return false;
    py_shrink(argc);
    return true;
}

static bool list_iter(int argc, py_Ref argv) { return on_copy(argc, argv, __iter__); }
static bool list_repr(int argc, py_Ref argv) { return on_copy(argc, argv, __repr__); }
static bool list_eq(int argc, py_Ref argv) { return on_copy(argc, argv, __eq__); }
static bool list_ne(int argc, py_Ref argv) { return on_copy(argc, argv, __ne__); }
static bool list_contains(int argc, py_Ref argv) { return on_copy(argc, argv, __contains__); }

// ---------- The world ----------

// 1: *out is the entity's component; 0: it has none; -1: an exception
static int find_view(Py *py, Entity entity, py_Ref type, ScriptView *out) {
    if (type->type != tp_str) { TypeError("expected the name of a component type, not '%t'", type->type); return -1; }
    py_Name name = py_namev(py_tosv(type));
    ComponentEntry *entry = &py->components[((uintptr_t)name >> 4) % COMPONENT_CACHE];         // names are only looked up once
    if (entry->type == name) { *out = entry->view; return H->view_of(py->vm, out, entity); }
    int found = H->view(py->vm, entity, py_tostr(type), out);
    if (found < 0) Py_ThrowHostError(py);
    if (found > 0) { entry->type = name; entry->view = *out; }
    return found;
}

static bool world_get(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    Py *py = py_of();
    Entity entity;
    ScriptView view;
    if (!Py_ToEntity(&argv[0], &entity)) return false;
    int found = find_view(py, entity, &argv[1], &view);
    if (found < 0) return false;
    py_TValue value = *py_None();
    if (found && !new_view(py, &view, &value)) return false;
    py_assign(py_retval(), &value);
    return true;
}

static bool world_has(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    Entity entity;
    ScriptView view;
    if (!Py_ToEntity(&argv[0], &entity)) return false;
    int found = find_view(py_of(), entity, &argv[1], &view);
    if (found >= 0) py_newbool(py_retval(), found);
    return found >= 0;
}

// world.add(entity, "Spin", {"speed": 2}) or world.add(entity, "Spin", speed=2)
static bool world_add(int argc, py_Ref argv) {
    PY_CHECK_ARGC(4);
    Py *py = py_of();
    Entity entity;
    ScriptView view;
    if (!Py_ToEntity(&argv[0], &entity) || !py_checkstr(&argv[1])) return false;
    const char *type = py_tostr(&argv[1]);
    if (!H->add_component(py->vm, entity, type) || H->view(py->vm, entity, type, &view) <= 0) return Py_ThrowHostError(py);
    if (!py_isnone(&argv[2]) && !assign_view(py, &view, &argv[2])) return false;
    if (!assign_view(py, &view, &argv[3])) return false;
    py_TValue value;
    if (!new_view(py, &view, &value)) return false;
    py_assign(py_retval(), &value);
    return true;
}

// world.each("Transform", "Spin"): the entities are listed when the loop starts and each is checked again
// when its turn comes, so the loop may create, destroy, add and remove freely
#define EACH_MAX 8
typedef struct { Entity *entities; int count, at, type_count; ScriptView views[EACH_MAX]; } Each;

static void each_dtor(void *ud) { if (((Each *)ud)->entities) H->free_entities(((Each *)ud)->entities); }

static bool each_next(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    Py *py = py_of();
    Each *each = py_touserdata(argv);
    while (each->at < each->count) {
        Entity entity = each->entities[each->at++];
        bool all = true;
        for (int i = 0; all && i < each->type_count; i++) all = H->view_of(py->vm, &each->views[i], entity);
        if (!all) continue;
        py_TValue row;
        py_ObjectRef items = py_newtuple(&row, each->type_count + 1);
        for (int i = 0; i <= each->type_count; i++) py_newnone(&items[i]);
        py_newint(&items[0], entity);
        for (int i = 0; i < each->type_count; i++) if (!new_view(py, &each->views[i], &items[i + 1])) return false;
        py_assign(py_retval(), &row);
        return true;
    }
    return StopIteration();
}

static bool each_iter(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_assign(py_retval(), argv);
    return true;
}

static bool world_each(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    Py *py = py_of();
    int n = py_tuple_len(argv);
    const char *names[EACH_MAX];
    if (n < 1 || n > EACH_MAX) return TypeError("world.each takes 1 to %d type names", EACH_MAX);
    for (int i = 0; i < n; i++) {
        if (!py_checkstr(py_tuple_getitem(argv, i))) return false;
        names[i] = py_tostr(py_tuple_getitem(argv, i));
    }
    py_TValue out;
    Each *each = py_newobject(&out, py->each, 0, sizeof *each);
    memset(each, 0, sizeof *each);
    each->type_count = n;
    each->count = H->entities(py->vm, names, n, &each->entities);
    if (each->count < 0) return Py_ThrowHostError(py);
    for (int i = 0; each->count && i < n; i++) if (H->view(py->vm, each->entities[0], names[i], &each->views[i]) <= 0) return Py_ThrowHostError(py);
    py_assign(py_retval(), &out);
    return true;
}

// ---------- Opening ----------

bool Py_OpenViews(Py *py) {
    py->view_names = calloc(512, sizeof *py->view_names);     // (never moves: views point into it)
    if (!py->view_names) return Py_Throw(py, "not enough memory");
    py_Type t = py->component = py_newtype("Component", tp_object, NULL, NULL);
    py_bindmagic(t, __repr__, component_repr);
    py_tphookattributes(t, component_getattribute, component_setattribute, component_delattribute, NULL);
    py_tpsetfinal(t);
    t = py->component_list = py_newtype("ComponentList", tp_object, NULL, NULL);
    py_bindmagic(t, __getitem__, list_getitem);
    py_bindmagic(t, __setitem__, list_setitem);
    py_bindmagic(t, __len__, list_len);
    py_bindmagic(t, __iter__, list_iter);
    py_bindmagic(t, __repr__, list_repr);
    py_bindmagic(t, __eq__, list_eq);
    py_bindmagic(t, __ne__, list_ne);
    py_bindmagic(t, __contains__, list_contains);
    py_tpsetfinal(t);
    t = py->each = py_newtype("EntityIterator", tp_object, NULL, each_dtor);
    py_bindmagic(t, __iter__, each_iter);
    py_bindmagic(t, __next__, each_next);
    return true;
}

// The functions of the world that work with components, over the ones Lua has
bool Py_OpenWorld(Py *py) {
    py_bind(&py->world, "get(entity, type)", world_get);
    py_bind(&py->world, "has(entity, type)", world_has);
    py_bind(&py->world, "add(entity, type, fields=None, **values)", world_add);
    py_bind(&py->world, "each(*types)", world_each);
    return true;
}

void Py_CloseViews(Py *py) {
    for (int i = 0; i < py->view_names_count; i++) free(py->view_names[i].names);
    free(py->view_names);
}
