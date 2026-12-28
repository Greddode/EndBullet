// Values between Python and the engine: plain data is copied, functions are wrapped, and what has an
// identity in the engine (an Inventory, a level's data) is a live object here.
#include "py.h"
#define SCRIPT_API_SIGNATURES
#include "script_api.h"
#include "prelude_py.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 48
#define MAX_RESULTS 16

struct Live {
    Py         *py;
    const void *id;                          // the engine's address
    int         object;                      // kept (ScriptHost.keep)
    bool        table;                       // a plain table: a list, or names to values
    PyObject   *value;                       // the Python object, which this does not keep alive
    Live       *next;
};

// ---------- To the engine ----------

void Row_Begin(Row *row) {
    row->values = row->few;
    row->count = 0;
    row->cap = (int)(sizeof row->few / sizeof *row->few);
}

void Row_End(Row *row) { if (row->values != row->few) free(row->values); }

bool Row_AddValue(Row *row, ScriptValue value) {
    if (row->count == row->cap) {
        ScriptValue *n = realloc(row->values == row->few ? NULL : row->values, (size_t)row->cap * 2 * sizeof *n);
        if (!n) return Py_Throw(py_of(), "not enough memory");
        if (row->values == row->few) memcpy(n, row->few, sizeof row->few);
        row->values = n;
        row->cap *= 2;
    }
    row->values[row->count++] = value;
    return true;
}

static bool add_kind(Row *row, ScriptValueKind kind) { return Row_AddValue(row, (ScriptValue){ .kind = kind }); }
static bool add_integer(Row *row, int64_t x) { return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = x }); }
static bool add_number(Row *row, double x) { return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_NUMBER, .as.number = x }); }
static bool add_text(Row *row, const char *text, size_t length) { return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_STRING, .as.string = text, .length = length }); }

static bool add(Row *row, py_Ref value, int depth);

static bool add_list(Row *row, py_Ref items, int length, int depth) {
    if (!add_kind(row, SCRIPT_TABLE)) return false;
    for (int i = 0; i < length; i++)
        if (!py_isnone(&items[i]) && !(add_integer(row, (int64_t)i + 1) && add(row, &items[i], depth + 1))) return false;
    return add_kind(row, SCRIPT_END);
}

typedef struct { Row *row; int depth; } Adding;

static bool add_item(py_Ref key, py_Ref value, void *ctx) {
    const Adding *a = ctx;
    if (py_isnone(value)) return true;
    if (key->type != tp_str && key->type != tp_int && key->type != tp_float)
        return TypeError("the engine takes a dict with names or numbers for its keys, not '%t'", key->type);
    return add(a->row, key, a->depth + 1) && add(a->row, value, a->depth + 1);
}

static bool add_vector(Row *row, Py *py, int kind, const double *values, int given) {
    (void)py;
    if (!add_kind(row, SCRIPT_TABLE)) return false;
    for (int i = 0; Py_VectorParts[kind][i]; i++)
        if ((given >> i & 1) && !(add_text(row, &Py_VectorParts[kind][i], 1) && (kind == COLOR ? add_integer(row, (int64_t)values[i]) : add_number(row, values[i])))) return false;
    return add_kind(row, SCRIPT_END);
}

// A component goes as a table of its fields
static bool add_view(Row *row, Py *py, ScriptView *view, int depth) {
    int count = H->view_count(view);
    if (!add_kind(row, SCRIPT_TABLE)) return false;
    for (int i = 0; i < count; i++) {
        py_TValue part;
        const char *name = H->view_name(view, i);
        if (!Py_ReadPart(py, view, i, &part)) return false;
        if (py_isnone(&part)) continue;
        // (text of a component is copied for Python: it has to last until the row is used)
        py_push(&part);
        if (!(name ? add_text(row, name, strlen(name)) : add_integer(row, (int64_t)i + 1)) || !add(row, &part, depth + 1)) return false;
    }
    return add_kind(row, SCRIPT_END);
}

// Every use of a method makes a new object of it (self.on_hit). The engine is given the one it has, so
// that what was added with it can be removed with it.
static void *same_method(Py *py, py_Ref value) {
    const py_TValue *slots = PyObject__slots(value->_obj);
    for (Held *h = py->held.next; h != &py->held; h = h->next) {
        if (h->function.type != tp_boundmethod) continue;
        const py_TValue *other = PyObject__slots(h->function._obj);
        if (slots[0].is_ptr && slots[0]._obj == other[0]._obj && slots[1].is_ptr && slots[1]._obj == other[1]._obj) return h->function._obj;
    }
    return value->_obj;
}

static bool add_callback(Row *row, Py *py, py_Ref value) {
    void *function = value->type == tp_boundmethod ? same_method(py, value) : value->is_ptr ? value->_obj : NULL;
    if (!function) return TypeError("the engine takes no built-in function: give it a lambda that calls it");
    return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_CALLBACK, .as.callback = { function, py } });
}

static bool add(Row *row, py_Ref value, int depth) {
    Py *py = py_of();
    switch (value->type) {
    case tp_NoneType: return add_kind(row, SCRIPT_NIL);
    case tp_bool:  return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_BOOL, .as.boolean = py_tobool(value) });
    case tp_int:   return add_integer(row, py_toint(value));
    case tp_float: return add_number(row, py_tofloat(value));
    case tp_str:   { c11_sv s = py_tosv(value); return add_text(row, s.data, (size_t)s.size); }
    case tp_bytes: { int n; const unsigned char *s = py_tobytes(value, &n); return add_text(row, (const char *)s, (size_t)n); }
    case tp_function: case tp_boundmethod: case tp_nativefunc: case tp_type: return add_callback(row, py, value);
    case tp_vec2: { c11_vec2 v = py_tovec2(value); return add_vector(row, py, VECTOR2, (double[]){ v.x, v.y }, 3); }
    case tp_vec3: { c11_vec3 v = py_tovec3(value); return add_vector(row, py, VECTOR3, (double[]){ v.x, v.y, v.z }, 7); }
    default: break;
    }
    if (value->type == py->live) return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = ((Live *)py_touserdata(value))->object });
    if (value->type == py->function) return Row_AddValue(row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = ((EngineFunction *)py_touserdata(value))->function });
    if (Py_IsVector(py, value)) {
        double v[4];
        return Py_VectorValues(py, value, v) && add_vector(row, py, Py_VectorKind(value), v, 15);
    }
    if (depth >= MAX_DEPTH) return TypeError("a value nested too deeply to give to the engine (does it contain itself?)");
    ScriptView *view = Py_GetView(py, value);
    if (view) return add_view(row, py, view, depth);
    if (value->type == tp_list) return add_list(row, py_list_data(value), py_list_len(value), depth);
    if (value->type == tp_tuple) return add_list(row, py_tuple_data(value), py_tuple_len(value), depth);
    if (py_isinstance(value, tp_dict))
        return add_kind(row, SCRIPT_TABLE) && py_dict_apply(value, add_item, &(Adding){ row, depth }) && add_kind(row, SCRIPT_END);
    if (strcmp(py_tpname(value->type), "set") == 0) return TypeError("the engine takes no set: give it list(the_set)");
    if (value->type == tp_generator || value->type == tp_range) return TypeError("the engine takes no '%t': give it a list of it, list(...)", value->type);
    return TypeError("the engine takes no '%t' object: give it a dict, a list or a plain value", value->type);
}

bool Row_Add(Row *row, py_Ref value) { return add(row, value, 0); }

bool Py_ToEntity(py_Ref value, Entity *out) {
    *out = ENTITY_NULL;
    if (py_isnone(value)) return true;
    if (value->type != tp_int || py_toint(value) < 0 || py_toint(value) > UINT32_MAX) return TypeError("expected an entity, not '%t'", value->type);
    *out = (Entity)py_toint(value);
    return true;
}

// ---------- From the engine ----------

static bool is_utf8(const unsigned char *s, size_t n) {
    for (size_t i = 0; i < n;) {
        int more = s[i] < 0x80 ? 0 : s[i] >= 0xC2 && s[i] < 0xE0 ? 1 : (s[i] & 0xF0) == 0xE0 ? 2 : s[i] >= 0xF0 && s[i] < 0xF5 ? 3 : -1;
        if (more < 0 || i + (size_t)more >= n) return false;
        for (int k = 1; k <= more; k++) if ((s[i + (size_t)k] & 0xC0) != 0x80) return false;
        i += (size_t)more + 1;
    }
    return true;
}

void Py_NewText(py_OutRef out, const char *text, size_t length) {
    if (is_utf8((const unsigned char *)text, length)) py_newstrv(out, (c11_sv){ text, (int)length });
    else memcpy(py_newbytes(out, (int)length), text, length);
}

static bool copy_table(Py *py, int slot, bool table, int depth, py_OutRef out);
static bool live_object(Py *py, const ScriptValue *v, py_OutRef out);
static bool new_function(Py *py, const ScriptValue *v, const char *name, py_OutRef out);

static bool from_host(Py *py, const ScriptValue *v, bool table, int depth, py_OutRef out) {
    switch (v->kind) {
    case SCRIPT_BOOL:     py_newbool(out, v->as.boolean); return true;
    case SCRIPT_INTEGER:  py_newint(out, v->as.integer); return true;
    case SCRIPT_NUMBER:   py_newfloat(out, v->as.number); return true;
    case SCRIPT_STRING:   Py_NewText(out, v->as.string, v->length); return true;
    case SCRIPT_ENTITY:   if (v->as.entity) py_newint(out, v->as.entity); else py_newnone(out); return true;
    case SCRIPT_TABLE:    return copy_table(py, v->as.slot, table, depth, out);
    case SCRIPT_OBJECT:   return live_object(py, v, out);
    case SCRIPT_FUNCTION: return new_function(py, v, NULL, out);
    default:              py_newnone(out); return true;
    }
}

bool Py_FromHost(Py *py, const ScriptValue *v, bool table, py_OutRef out) { return from_host(py, v, table, 0, out); }

// A table that has the parts of a vector or color and nothing else is one
static int vector_in(Py *py, int slot, double *parts) {
    static const char places[] = "xyzw", tints[] = "rgba";
    int found = 0, cursor = 0, mark = H->mark(py->vm), kind = -1;
    ScriptValue key, value;
    unsigned have = 0, colors = 0;
    while (H->next(py->vm, slot, true, &cursor, &key, &value)) {
        if (++found > 4 || key.kind != SCRIPT_STRING || key.length != 1 || (value.kind != SCRIPT_NUMBER && value.kind != SCRIPT_INTEGER)) { have = colors = 0; break; }
        const char *at = strchr(places, key.as.string[0]), *color = strchr(tints, key.as.string[0]);
        double x = value.kind == SCRIPT_NUMBER ? value.as.number : (double)value.as.integer;
        if (at && *at) { have |= 1u << (at - places); parts[at - places] = x; }
        else if (color && *color) { colors |= 1u << (color - tints); parts[color - tints] = x; }
        else { have = colors = 0; break; }
    }
    if (!colors) kind = have == 3 ? VECTOR2 : have == 7 ? VECTOR3 : have == 15 ? QUATERNION : -1;
    else if (!have && colors == 15) kind = COLOR;
    H->reset(py->vm, mark);
    return kind;
}

static bool copy_table(Py *py, int slot, bool table, int depth, py_OutRef out) {
    if (depth >= MAX_DEPTH) return TypeError("a table nested too deeply (does it contain itself?)");
    int length = H->list_length(py->vm, slot), cursor = 0;
    ScriptValue key, value;
    double parts[4];
    int kind = length < 0 ? vector_in(py, slot, parts) : -1;
    if (kind >= 0) { Py_NewVector(py, kind, parts, out); return true; }
    bool list = length > 0 || (length == 0 && !table);
    py_TValue result;
    if (list) {
        py_newlistn(&result, length);
        for (int i = 0; i < length; i++) py_newnone(py_list_getitem(&result, i));
    } else {
        if (!py_tpcall(py->table, 0, NULL)) return false;
        result = *py_retval();
    }
    int mark = H->mark(py->vm);
    bool ok = true;
    while (ok && H->next(py->vm, slot, false, &cursor, &key, &value)) {
        py_TValue item, name;
        ok = from_host(py, &value, false, depth + 1, &item);
        if (ok && list) py_list_setitem(&result, (int)key.as.integer - 1, &item);
        else ok = ok && from_host(py, &key, false, MAX_DEPTH, &name) && py_dict_setitem(&result, &name, &item);
    }
    H->reset(py->vm, mark);
    *out = result;
    return ok;
}

// ---------- Tables of the engine, copied ----------

// table.name is table["name"], or None. Methods of a dict are there to be called, table.items(), even if it
// has something of that name.
static bool table_getattribute(py_Ref self, py_Name name) {
    int found = py_dict_getitem(self, py_name2ref(name));
    if (found) return found > 0;
    py_Ref method = py_tpfindname(self->type, name);
    if (method && (method->type == tp_nativefunc || method->type == tp_function)) { py_newboundmethod(py_retval(), self, method); return true; }
    if (method) { py_assign(py_retval(), method); return true; }
    if (py_name2str(name)[0] == '_' && py_name2str(name)[1] == '_') return AttributeError(self, name);
    py_newnone(py_retval());
    return true;
}

static bool table_setattribute(py_Ref self, py_Name name, py_Ref value) { return py_dict_setitem(self, py_name2ref(name), value); }

static bool table_delattribute(py_Ref self, py_Name name) {
    int found = py_dict_delitem(self, py_name2ref(name));
    return found < 0 ? false : found ? true : AttributeError(self, name);
}

// ---------- Functions of the engine ----------

static bool call_engine(Py *py, const EngineFunction *f, Row *row) {
    ScriptValue values[MAX_RESULTS];
    int count = 0, mark = H->mark(py->vm), wanted = f->results;
    bool table = f->table;
    py_TValue result = *py_None();
    bool ok = H->call(py->vm, f->function, row->values, row->count, f->object, values, MAX_RESULTS, &count);
    if (!ok) Py_ThrowHostError(py);
    else if (wanted ? wanted > 1 : count > 1) {
        int n = wanted ? wanted : count < MAX_RESULTS ? count : MAX_RESULTS;
        py_ObjectRef items = py_newtuple(&result, n);
        for (int i = 0; i < n; i++) py_newnone(&items[i]);
        for (int i = 0; ok && i < n && i < count; i++) ok = Py_FromHost(py, &values[i], false, &items[i]);
    } else if (count) ok = Py_FromHost(py, &values[0], table, &result);
    else py_newnone(&result);
    H->reset(py->vm, mark);
    if (ok) py_assign(py_retval(), &result);
    return ok;
}

// One of the engine's modules or the world's: arguments stand in the order of its signature
static bool named_call(int argc, py_Ref argv) {
    Py *py = py_of();
    const EngineFunction *f = (const EngineFunction *)(uintptr_t)py_toint(py_getslot(py_inspect_currentfunction(), 0));
    Row row;
    Row_Begin(&row);
    bool ok = true;
    if (f->self) ok = Row_AddValue(&row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = f->self });
    // What was left out is None. At the end it is not passed at all.
    if (f->variadic < 0) while (argc > f->required && py_isnone(&argv[argc - 1])) argc--;
    for (int i = 0; ok && i < argc; i++) {
        if (i != f->variadic) { ok = Row_Add(&row, &argv[i]); continue; }
        int n = py_tuple_len(&argv[i]);
        for (int k = 0; ok && k < n; k++) ok = Row_Add(&row, py_tuple_getitem(&argv[i], k));
    }
    ok = ok && call_engine(py, f, &row);
    Row_End(&row);
    return ok;
}

// A function that has no signature here: of an object, of a Lua script or of the game's own
static bool function_call(int argc, py_Ref argv) {
    Py *py = py_of();
    const EngineFunction *f = py_touserdata(argv);
    Row row;
    Row_Begin(&row);
    bool ok = !f->self || Row_AddValue(&row, (ScriptValue){ .kind = SCRIPT_OBJECT, .as.object = f->self });
    for (int i = 1; ok && i < argc; i++) ok = Row_Add(&row, &argv[i]);
    ok = ok && call_engine(py, f, &row);
    Row_End(&row);
    return ok;
}

static bool function_repr(int argc, py_Ref argv) {
    (void)argc; (void)argv;
    py_newstr(py_retval(), "<function of the engine>");
    return true;
}

static void function_dtor(void *ud) {
    EngineFunction *f = ud;
    Py *py = py_of();
    if (f->function) H->drop(py->vm, f->function);
    if (f->self) H->drop(py->vm, f->self);
}

static void describe(EngineFunction *f, const char *module, const char *name) {
    for (int i = 0; script_api_results[i].name; i++)
        if (strcmp(script_api_results[i].name, name) == 0 && strcmp(script_api_results[i].module, module) == 0) {
            f->results = script_api_results[i].results;
            f->object = script_api_results[i].object;
        }
}

static bool new_function(Py *py, const ScriptValue *v, const char *name, py_OutRef out) {
    EngineFunction *f = py_newobject(out, py->function, 0, sizeof *f);
    memset(f, 0, sizeof *f);
    f->variadic = -1;
    f->method = (v->length & SCRIPT_METHOD) != 0;
    f->function = H->keep(py->vm, v->as.slot);
    if (!f->function) return Py_ThrowHostError(py);
    if (name && (v->length & SCRIPT_FROM_ENGINE)) describe(f, "", name);
    return true;
}

// signature: a line of script_api_signatures, or -1
static bool new_named_function(Py *py, const ScriptValue *v, const char *module, const char *name, int signature, int self, py_OutRef out) {
    EngineFunction *f = calloc(1, sizeof *f);
    if (!f || !GROW(py->functions, py->function_count, py->function_cap, 256)) { free(f); return Py_Throw(py, "not enough memory"); }
    py->functions[py->function_count++] = f;
    f->self = self;
    f->variadic = -1;
    f->function = H->keep(py->vm, v->as.slot);
    if (!f->function) return Py_ThrowHostError(py);
    describe(f, strcmp(module, "World") == 0 ? "" : module, name);
    char any[128];
    snprintf(any, sizeof any, "%.100s(*values)", name);
    const char *text = signature >= 0 ? script_api_signatures[signature].signature : any;
    if (signature >= 0) f->table = script_api_signatures[signature].table;
    int at = 0;
    for (const char *p = strchr(text, '(') + 1; *p && *p != ')'; at++) {
        size_t n = strcspn(p, ",)");
        if (*p == '*') f->variadic = at;
        else if (!memchr(p, '=', n)) f->required = at + 1;
        p += n;
        while (*p == ',' || *p == ' ') p++;
    }
    py_newfunction(out, text, named_call, NULL, 1);
    py_newint(py_getslot(out, 0), (py_i64)(uintptr_t)f);
    return true;
}

// ---------- Live objects ----------

static Live **live_bucket(Py *py, const void *id) { return &py->lives[((uintptr_t)id >> 4) % LIVE_BUCKETS]; }

static void live_dtor(void *ud) {
    Live *live = ud;
    if (!live->object) return;
    Live **at = live_bucket(live->py, live->id);
    while (*at != live) at = &(*at)->next;
    *at = live->next;
    H->drop(live->py->vm, live->object);
}

static bool live_object(Py *py, const ScriptValue *v, py_OutRef out) {
    const void *id = H->identity(py->vm, v->as.slot);
    Live **bucket = live_bucket(py, id);
    for (Live *l = *bucket; l; l = l->next) {
        if (l->id != id) continue;
        memset(out, 0, sizeof *out);
        out->type = py->live;
        out->is_ptr = true;
        out->_obj = l->value;
        return true;
    }
    Live *live = py_newobject(out, py->live, 0, sizeof *live);
    memset(live, 0, sizeof *live);
    live->object = H->keep(py->vm, v->as.slot);
    if (!live->object) return Py_ThrowHostError(py);
    live->py = py;
    live->id = id;
    live->table = !v->length;
    live->value = out->_obj;
    live->next = *bucket;
    *bucket = live;
    return true;
}

// A list counts from 1 in the engine and from 0 here. What is a list: a table with an element 1. An empty
// one can become a list. Returns its length, -1 if it is no list.
static int list_length(const Live *live) {
    if (!live->table) return -1;
    ScriptVM *vm = live->py->vm;
    int mark = H->mark(vm), slot = H->slot_of(vm, live->object);
    int n = slot ? H->length(vm, slot) : -1;
    if (n == 0 && H->list_length(vm, slot) != 0) n = -1;
    H->reset(vm, mark);
    return n;
}

static int count_keys(const Live *live) {
    ScriptVM *vm = live->py->vm;
    int mark = H->mark(vm), slot = H->slot_of(vm, live->object), cursor = 0, n = 0;
    ScriptValue key, value;
    while (slot && H->next(vm, slot, true, &cursor, &key, &value)) n++;
    H->reset(vm, mark);
    return n;
}

static bool live_read(const Live *live, const ScriptValue *key, py_OutRef out) {
    Py *py = live->py;
    ScriptValue v = { 0 };
    int mark = H->mark(py->vm);
    bool ok = H->get(py->vm, live->object, key, &v);
    if (!ok) Py_ThrowHostError(py);
    else if (v.kind == SCRIPT_FUNCTION) {
        ok = new_function(py, &v, key->kind == SCRIPT_STRING ? key->as.string : NULL, out);
        if (ok && (v.length & SCRIPT_METHOD)) {               // called on the object it was got from
            int slot = H->slot_of(py->vm, live->object);
            ((EngineFunction *)py_touserdata(out))->self = slot ? H->keep(py->vm, slot) : 0;
        }
    } else ok = Py_FromHost(py, &v, false, out);
    H->reset(py->vm, mark);
    return ok;
}

static bool live_write(const Live *live, const ScriptValue *key, py_Ref value) {
    Row row;
    Row_Begin(&row);
    bool ok = Row_Add(&row, value);
    if (ok && !H->set(live->py->vm, live->object, key, row.values, row.count)) ok = Py_ThrowHostError(live->py);
    Row_End(&row);
    return ok;
}

static ScriptValue text_key(py_Name name) {
    c11_sv s = py_name2sv(name);
    return (ScriptValue){ .kind = SCRIPT_STRING, .as.string = s.data, .length = (size_t)s.size };
}

static bool live_getattribute(py_Ref self, py_Name name) {
    const Live *live = py_touserdata(self);
    Py *py = live->py;
    ScriptValue key = text_key(name);
    bool hidden = key.length > 4 && strncmp(key.as.string, "__", 2) == 0;
    py_TValue value;
    if (!hidden) {
        if (!live_read(live, &key, &value)) return false;
        if (!py_isnone(&value)) { py_assign(py_retval(), &value); return true; }
        // A table has what lists or dicts have. An empty one may be either.
        const char *kinds[2] = { NULL, NULL };
        int n = list_length(live);
        if (live->table) { kinds[0] = n >= 0 ? "ListMethods" : "DictMethods"; if (n == 0) kinds[1] = "DictMethods"; }
        for (int i = 0; i < 2 && kinds[i]; i++) {
            py_ItemRef methods = py_getdict(&py->prelude, py_name(kinds[i])), f = methods ? py_getdict(methods, name) : NULL;
            if (f && f->type == tp_function) { py_newboundmethod(py_retval(), self, f); return true; }
        }
        py_newnone(py_retval());
        return true;
    }
    py_Ref of_class = py_tpfindname(self->type, name);
    if (!of_class) return AttributeError(self, name);
    if (of_class->type == tp_nativefunc) py_newboundmethod(py_retval(), self, of_class);
    else if (of_class->type == tp_property) return py_call(py_getslot(of_class, 0), 1, self);
    else py_assign(py_retval(), of_class);
    return true;
}

static bool live_setattribute(py_Ref self, py_Name name, py_Ref value) {
    ScriptValue key = text_key(name);
    return live_write(py_touserdata(self), &key, value);
}

static bool live_delattribute(py_Ref self, py_Name name) { return live_setattribute(self, name, py_None()); }
static bool no_methods(py_Ref self, py_Name name) { (void)self; (void)name; return false; }       // they are found by live_getattribute, after its own

// The engine's key for table[key]. *in_list: it is an element
static bool live_key(const Live *live, py_Ref key, ScriptValue *out, bool *in_list) {
    *in_list = false;
    if (key->type == tp_int) {
        int64_t i = py_toint(key);
        int n = list_length(live);
        if (n > 0 && i < 0) i += n;
        *in_list = n >= 0 && i >= 0 && i <= n;
        *out = (ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = i + *in_list };
        return true;
    }
    Row row;
    Row_Begin(&row);
    bool ok = key->type == tp_str || key->type == tp_float || key->type == tp_bool ? Row_Add(&row, key) : TypeError("'%t' is no key for a table of the engine", key->type);
    if (ok) *out = row.values[0];
    Row_End(&row);
    return ok;
}

static bool live_getitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    const Live *live = py_touserdata(argv);
    ScriptValue key;
    bool in_list;
    py_TValue value;
    if (!live_key(live, &argv[1], &key, &in_list) || !live_read(live, &key, &value)) return false;
    if (py_isnone(&value)) {
        if (list_length(live) > 0 && argv[1].type == tp_int) return IndexError("list index out of range");
        return KeyError(&argv[1]);
    }
    py_assign(py_retval(), &value);
    return true;
}

static bool live_setitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(3);
    const Live *live = py_touserdata(argv);
    ScriptValue key;
    bool in_list;
    if (!live_key(live, &argv[1], &key, &in_list) || !live_write(live, &key, &argv[2])) return false;
    py_newnone(py_retval());
    return true;
}

static bool live_delitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    py_push(&argv[0]);
    py_push(&argv[1]);
    py_pushnone();
    if (!live_setitem(3, py_peek(-3))) return false;
    py_shrink(3);
    return true;
}

static bool live_len(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Live *live = py_touserdata(argv);
    int n = list_length(live);
    py_newint(py_retval(), n >= 0 ? n : count_keys(live));
    return true;
}

static bool live_bool(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Live *live = py_touserdata(argv);
    py_newbool(py_retval(), !live->table || list_length(live) != 0);
    return true;
}

// The elements of a list, or the names in a table, as they are now
static bool live_items(const Live *live, bool names, py_OutRef out) {
    Py *py = live->py;
    int n = names ? -1 : list_length(live), mark = H->mark(py->vm), slot = H->slot_of(py->vm, live->object), cursor = 0;
    bool ok = slot != 0;
    py_TValue list;
    py_newlist(&list);
    ScriptValue key, value;
    for (int i = 1; ok && i <= n; i++) {
        py_TValue item;
        ok = live_read(live, &(ScriptValue){ .kind = SCRIPT_INTEGER, .as.integer = i }, &item);
        if (ok) py_list_append(&list, &item);
    }
    while (n < 0 && ok && H->next(py->vm, slot, true, &cursor, &key, &value)) {
        if (key.kind == SCRIPT_OBJECT || key.kind == SCRIPT_FUNCTION) continue;
        py_TValue name;
        ok = Py_FromHost(py, &key, false, &name);
        if (ok) py_list_append(&list, &name);
    }
    H->reset(py->vm, mark);
    *out = list;
    return ok;
}

static bool live_iter(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_StackRef list = py_pushtmp();
    py_newnone(list);
    if (!live_items(py_touserdata(argv), false, list) || !py_iter(list)) return false;
    py_pop();
    return true;
}

static bool live_contains(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    const Live *live = py_touserdata(argv);
    if (list_length(live) > 0) {
        py_StackRef list = py_pushtmp();
        py_newnone(list);
        if (!live_items(live, false, list)) return false;
        for (int i = 0; i < py_list_len(list); i++) {
            int same = py_equal(py_list_getitem(list, i), &argv[1]);
            if (same < 0) return false;
            if (same) { py_pop(); py_newbool(py_retval(), true); return true; }
        }
        py_pop();
        py_newbool(py_retval(), false);
        return true;
    }
    ScriptValue key;
    bool in_list;
    py_TValue value;
    if (!live_key(live, &argv[1], &key, &in_list) || !live_read(live, &key, &value)) return false;
    py_newbool(py_retval(), !py_isnone(&value));
    return true;
}

static bool live_repr(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Live *live = py_touserdata(argv);
    if (!live->table) { py_newstr(py_retval(), "<object of the engine>"); return true; }
    return py_call(py_getdict(&live->py->prelude, py_name("show")), 1, argv);
}

// ---------- Opening ----------

// For show in the prelude: True for a list, False for another plain table, None for an object
static bool live_plain(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Live *live = py_touserdata(argv);
    if (live->table) py_newbool(py_retval(), list_length(live) >= 0); else py_newnone(py_retval());
    return true;
}

static const char *module_name(py_Ref module) {
    py_ItemRef name = py_getdict(module, __name__);
    return name && name->type == tp_str ? py_tostr(name) : "";
}

// What a module has besides functions and constants is read when it is asked for
static bool module_getattr(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    Py *py = py_of();
    const char *module = module_name(argv), *name = py_tostr(&argv[1]);
    ScriptValue table = { 0 }, v = { 0 }, key = { .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) };
    int mark = H->mark(py->vm), kept = 0;
    bool ok = H->global(py->vm, module, &table) && table.kind == SCRIPT_OBJECT && (kept = H->keep(py->vm, table.as.slot)) != 0 && H->get(py->vm, kept, &key, &v);
    py_TValue value;
    if (!ok) Py_ThrowHostError(py);
    else ok = v.kind == SCRIPT_FUNCTION ? new_function(py, &v, name, &value) : Py_FromHost(py, &v, false, &value);
    if (kept) H->drop(py->vm, kept);
    H->reset(py->vm, mark);
    if (!ok) return false;
    if (py_isnone(&value)) return py_exception(tp_AttributeError, "%s has no '%s'", module, name);
    py_assign(py_retval(), &value);
    return true;
}

static bool module_repr(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_newfstr(py_retval(), "<%s of the engine>", module_name(argv));
    return true;
}

static void set_builtin(const char *name, py_Ref value) { py_setdict(pk_current_vm->builtins, py_name(name), value); }

static bool open_module(Py *py, const char *name) {
    int mark = H->mark(py->vm), cursor = 0;
    ScriptValue table, key, value;
    bool ok = H->global(py->vm, name, &table);
    if (!ok) return Py_ThrowHostError(py);
    if (table.kind == SCRIPT_OBJECT) {
        py_StackRef module = py_pushtmp();
        py_newobject(module, py->engine_module, -1, 0);
        py_newstr(py_emplacedict(module, __name__), name);
        int first = 0;
        while (script_api_signatures[first].name && strcmp(script_api_signatures[first].module, name) != 0) first++;
        while (ok && H->next(py->vm, table.as.slot, true, &cursor, &key, &value)) {
            if (key.kind != SCRIPT_STRING || (key.as.string[0] == '_' && value.kind != SCRIPT_INTEGER) || value.kind == SCRIPT_OBJECT) continue;
            py_TValue item;
            if (value.kind == SCRIPT_FUNCTION) {
                int s = first;
                while (script_api_signatures[s].name && (strcmp(script_api_signatures[s].module, name) != 0 || strcmp(script_api_signatures[s].name, key.as.string) != 0)) s++;
                ok = new_named_function(py, &value, name, key.as.string, script_api_signatures[s].name ? s : -1, 0, &item);
            } else ok = Py_FromHost(py, &value, false, &item);
            if (ok) py_setdict(module, py_name(key.as.string), &item);
        }
        set_builtin(name, module);
        py_pop();
    }
    H->reset(py->vm, mark);
    return ok;
}

static bool open_function(Py *py, const char *module, const char *name, const ScriptValue *v, int self, py_OutRef out) {
    int s = 0;
    while (script_api_signatures[s].name && (strcmp(script_api_signatures[s].module, module) != 0 || strcmp(script_api_signatures[s].name, name) != 0)) s++;
    return new_named_function(py, v, module, name, script_api_signatures[s].name ? s : -1, self, out);
}

bool Py_OpenValues(Py *py) {
    // Of no use in a game: it would end the program, or wait for a keyboard that is not there
    static const char *const without[] = { "exit", "input", "breakpoint", "quit", NULL };
    for (int i = 0; without[i]; i++) py_deldict(pk_current_vm->builtins, py_name(without[i]));

    py->error = pk_newtype("EngineError", tp_Exception, pk_current_vm->builtins, NULL, true, false);
    set_builtin("EngineError", py_tpobject(py->error));
    py->memory_error = pk_newtype("MemoryError", tp_Exception, pk_current_vm->builtins, NULL, true, false);
    set_builtin("MemoryError", py_tpobject(py->memory_error));

    py->table = py_newtype("Table", tp_dict, NULL, NULL);
    py_tphookattributes(py->table, table_getattribute, table_setattribute, table_delattribute, NULL);
    set_builtin("Table", py_tpobject(py->table));

    py->function = py_newtype("EngineFunction", tp_object, NULL, function_dtor);
    py_bindmagic(py->function, __call__, function_call);
    py_bindmagic(py->function, __repr__, function_repr);

    py->live = py_newtype("EngineObject", tp_object, NULL, live_dtor);
    py_bindmagic(py->live, __getitem__, live_getitem);
    py_bindmagic(py->live, __setitem__, live_setitem);
    py_bindmagic(py->live, __delitem__, live_delitem);
    py_bindmagic(py->live, __len__, live_len);
    py_bindmagic(py->live, __bool__, live_bool);
    py_bindmagic(py->live, __iter__, live_iter);
    py_bindmagic(py->live, __contains__, live_contains);
    py_bindmagic(py->live, __repr__, live_repr);
    py_bindproperty(py->live, "__plain__", live_plain, NULL);
    py_tphookattributes(py->live, live_getattribute, live_setattribute, live_delattribute, no_methods);

    py->engine_module = py_newtype("EngineModule", tp_object, NULL, NULL);
    py_bindmagic(py->engine_module, py_name("__getattr__"), module_getattr);
    py_bindmagic(py->engine_module, __repr__, module_repr);

    bool ok = true;
    for (int i = 0; ok && script_api_modules[i]; i++) ok = open_module(py, script_api_modules[i]);
    int mark = H->mark(py->vm);
    ScriptValue v = { 0 };
    py_TValue value;
    for (int i = 0; ok && script_api_globals[i]; i++) {
        if (strcmp(script_api_globals[i], "print") == 0) continue;               // Python's own, which goes to the log as well
        ok = H->global(py->vm, script_api_globals[i], &v);
        if (ok && v.kind == SCRIPT_FUNCTION) {
            ok = open_function(py, "", script_api_globals[i], &v, 0, &value);
            if (ok) set_builtin(script_api_globals[i], &value);
        }
    }
    // Everything Lua has, for what Lua scripts and the game's own C code add: Lua.some_table.some_function()
    if (ok) ok = H->global(py->vm, "_G", &v) && Py_FromHost(py, &v, false, &value);
    if (ok) set_builtin("Lua", &value);
    // The world: its functions, called on it
    if (ok) ok = H->global(py->vm, "world", &v);
    if (ok) {
        py_newobject(&py->world, py->engine_module, -1, 0);
        py_newstr(py_emplacedict(&py->world, __name__), "world");
        py->world_object = H->keep(py->vm, v.as.slot);
        for (int i = 0; ok && script_api_world[i]; i++) {
            const char *name = script_api_world[i];
            ScriptValue key = { .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) }, f;
            ok = H->get(py->vm, py->world_object, &key, &f) && f.kind == SCRIPT_FUNCTION && open_function(py, "World", name, &f, py->world_object, &value);
            if (ok) py_setdict(&py->world, py_name(name), &value);
        }
        set_builtin("world", &py->world);
    }
    H->reset(py->vm, mark);
    if (!ok && !py_checkexc()) Py_ThrowHostError(py);
    return ok;
}

static bool nothing(int argc, py_Ref argv) {
    (void)argc; (void)argv;
    py_newnone(py_retval());
    return true;
}

bool Py_OpenPrelude(Py *py) {
    char *code = malloc(prelude_py_size + 1);
    if (!code) return Py_Throw(py, "not enough memory");
    memcpy(code, prelude_py, prelude_py_size);
    code[prelude_py_size] = 0;
    py_GlobalRef module = py_newmodule("endbullet");          // 'from endbullet import ...' works too, below
    bool ok = py_exec(code, "<endbullet>", EXEC_MODE, module);
    free(code);
    if (!ok) return false;
    Py_OpenState(py, module);
    py->prelude = *module;
    py_ItemRef script = py_getdict(module, py_name("EntityScript"));
    py->entity_script = py_totype(script);
    // super().start() may be called whether there is one or not. (The engine only calls functions in Python.)
    for (int i = 0; script_api_hooks[i]; i++) py_bindmethod(py->entity_script, script_api_hooks[i], nothing);
    set_builtin("EntityScript", script);
    // The engine's names, for a code editor that wants to see them imported
    static const char *const more[] = { "world", "Lua", "EntityScript", "EngineError", "Table", "Vector2", "Vector3", "Vector4", "Quaternion", "Color",
                                        "vector2", "vector3", "vector4", "quaternion", "color", NULL };
    for (int list = 0; list < 3; list++) {
        const char *const *names = list == 0 ? script_api_modules : list == 1 ? script_api_globals : more;
        for (int i = 0; names[i]; i++) {
            py_ItemRef value = py_getdict(pk_current_vm->builtins, py_name(names[i]));
            if (value) py_setdict(module, py_name(names[i]), value);
        }
    }
    return true;
}

void Py_CloseValues(Py *py) {
    if (py->world_object) H->drop(py->vm, py->world_object);
    for (int i = 0; i < py->function_count; i++) {
        if (py->functions[i]->function) H->drop(py->vm, py->functions[i]->function);
        free(py->functions[i]);
    }
    free(py->functions);
    while (py->held.next != &py->held) {                      // the engine finds them gone (ScriptVM_Destroy)
        Held *h = py->held.next;
        py->held.next = h->next;
        h->next->prev = &py->held;
        free(h);
    }
}
