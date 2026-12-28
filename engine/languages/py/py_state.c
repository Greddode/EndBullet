// Saved games: what the scripts hold, as JSON. The prelude does the work; these are the functions it needs for that, and the
// language's save and load.
#include "py.h"
#include "pocketpy/interpreter/typeinfo.h"
#include "pocketpy/objects/codeobject.h"
#include <stdio.h>
#include <string.h>

static bool give_pair(const char *a, const char *b) {
    py_ObjectRef parts = py_newtuple(py_retval(), 2);
    py_newstr(&parts[0], a);
    py_newstr(&parts[1], b);
    return true;
}

// _view(value) -> (entity, "Light.color") for a component or a part of one, else None
static bool view_of(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const ScriptView *view = Py_GetView(py_of(), argv);
    if (!view) view = Py_VectorView(py_of(), argv);
    char path[256];
    if (!view || !ScriptView_Path(view, path, sizeof path)) { py_newnone(py_retval()); return true; }
    py_ObjectRef parts = py_newtuple(py_retval(), 2);
    py_newint(&parts[0], view->entity);
    py_newstr(&parts[1], path);
    return true;
}

// _live(value): an object of the engine
static bool is_live(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Py *py = py_of();
    py_newbool(py_retval(), argv->type == py->live || argv->type == py->table);
    return true;
}

static py_ItemRef in_file(const Py *py, const char *file, py_Name name) {
    if (!file[0]) return py_getbuiltin(name);
    for (int i = 0; i < py->source_count; i++) if (py->sources[i].module && strcmp(py->sources[i].name, file) == 0) return py_getdict(py->sources[i].module, name);
    return NULL;
}

// _place(value) -> (file, name) of a class or function at the top of a file ("" for Python's own), else None
static bool place_of(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    const Py *py = py_of();
    py_GlobalRef module = NULL;
    py_Name name = 0;
    if (argv->type == tp_type) {
        const py_TypeInfo *type = py_touserdata(argv);
        module = type->module;
        name = type->name;
    } else if (argv->type == tp_function) {
        const Function *f = py_touserdata(argv);
        module = f->module;
        name = py_name(f->decl->code.name->data);
    }
    const char *file = "";
    for (int i = 0; module && i < py->source_count; i++) if (py->sources[i].module == module) file = py->sources[i].name;
    py_ItemRef there = name ? in_file(py, file, name) : NULL;
    if (there && py_isidentical(there, argv)) return give_pair(file, py_name2str(name));
    py_newnone(py_retval());
    return true;
}

// _find(file, name) -> what has that place, or None
static bool find(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    py_ItemRef there = in_file(py_of(), py_tostr(&argv[0]), py_name(py_tostr(&argv[1])));
    if (there) *py_retval() = *there; else py_newnone(py_retval());
    return true;
}

// _method(value) -> (object, name) for a method taken from an object, else None
static bool method_of(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_ObjectRef f = argv->type == tp_boundmethod ? py_getslot(argv, 1) : NULL;
    if (!f || f->type != tp_function) { py_newnone(py_retval()); return true; }
    py_TValue of = *py_getslot(argv, 0);
    const char *name = ((const Function *)py_touserdata(f))->decl->code.name->data;
    py_ObjectRef parts = py_newtuple(py_retval(), 2);
    parts[0] = of;
    py_newstr(&parts[1], name);
    return true;
}

// _make(class): an object of it, without __init__
static bool make(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    PY_CHECK_ARG_TYPE(0, tp_type);
    if (!((const py_TypeInfo *)py_touserdata(argv))->is_python) { py_newnone(py_retval()); return true; }
    py_newobject(py_retval(), py_totype(argv), -1, 0);
    return true;
}

void Py_OpenState(Py *py, py_GlobalRef module) {
    static const struct { const char *name; py_CFunction function; } functions[] = {
        { "_view", view_of }, { "_live", is_live }, { "_place", place_of }, { "_find", find }, { "_method", method_of }, { "_make", make },
    };
    for (size_t i = 0; i < sizeof functions / sizeof *functions; i++) py_bindfunc(module, functions[i].name, functions[i].function);
    py_ItemRef vectors = py_getdict(module, py_name("_vectors"));
    for (int i = 0; vectors && i < VECTOR_KINDS; i++) {
        const py_TypeInfo *type = py_touserdata(py_tpobject(py->vectors[i]));
        py_dict_setitem_by_str(vectors, py_name2str(type->name), py_tpobject(py->vectors[i]));
    }
}

typedef struct { const int *instances; const Entity *entities; int count; ScriptWriteFn write; void *context; const char *bytes; size_t size; } State;

// Pushes [(entity, object, file), ...]
static void push_scripts(Py *py, const State *s) {
    py_StackRef list = py_pushtmp();
    py_newlistn(list, s->count);
    for (int i = 0; i < s->count; i++) py_newnone(py_list_getitem(list, i));
    for (int i = 0; i < s->count; i++) {
        const Instance *in = &py->instances[s->instances[i] - 1];
        py_ObjectRef parts = py_newtuple(py_list_getitem(list, i), 3);
        py_newint(&parts[0], s->entities[i]);
        parts[1] = in->object;
        py_newstr(&parts[2], py->sources[py->modules[in->module].source].name);
    }
}

static bool save(Py *py, void *arg) {
    const State *s = arg;
    py_push(py_getdict(&py->prelude, py_name("_save")));
    py_pushnil();
    push_scripts(py, s);
    if (!py_vectorcall(1, 0)) return false;
    py_push(py_retval());
    if (!py_json_dumps(py_peek(-1), 0)) return false;
    py_pop();
    int size;
    const char *text = py_tostrn(py_retval(), &size);
    s->write(s->context, text, (size_t)size);
    return true;
}

static bool load(Py *py, void *arg) {
    const State *s = arg;
    py_push(py_getdict(&py->prelude, py_name("_load")));
    py_pushnil();
    push_scripts(py, s);
    if (!py_json_loads(s->bytes)) return false;
    py_push(py_retval());
    if (!py_vectorcall(2, 0)) return false;
    py_push(py_retval());
    for (int i = 0; i < py_list_len(py_peek(-1)); i++) H->log(1, py_tostr(py_list_getitem(py_peek(-1), i)));
    py_pop();
    return true;
}

// As long as it takes: this is not the scripts' doing
static bool run(Py *py, bool (*body)(Py *, void *), State *s, const char *what) {
    char message[1024], whole[1100];
    uint32_t limit = py->limits.instruction_limit;
    py->limits.instruction_limit = 0;
    bool ok = Py_Run(py, body, s, message, sizeof message);
    py->limits.instruction_limit = limit;
    snprintf(whole, sizeof whole, "%s: %s", what, message);
    if (!ok) H->report_error(py->vm, whole);
    return ok;
}

bool Py_SaveState(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context) {
    return run(state, save, &(State){ .instances = instances, .entities = entities, .count = count, .write = write, .context = context }, "Save");
}

bool Py_LoadState(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size) {
    return run(state, load, &(State){ .instances = instances, .entities = entities, .count = count, .bytes = bytes, .size = size }, "Load");
}
