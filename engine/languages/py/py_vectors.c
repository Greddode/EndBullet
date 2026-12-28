// Vector2, Vector3, Vector4, Quaternion and Color. One type for two things: a value of its own (what
// vector3(1, 2, 3) makes), or the part of a component it was read from, in place: transform.position.x += 1
// moves the entity. Everything that calculates gives a new value of its own.
#include "py.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const char *const Py_VectorParts[VECTOR_KINDS] = { "xy", "xyz", "xyzw", "xyzw", "rgba" };
static const char *const type_names[VECTOR_KINDS] = { "Vector2", "Vector3", "Vector4", "Quaternion", "Color" };

typedef struct { int kind; bool in_place; union { double v[4]; ScriptView view; } as; } Vector;

static int parts_of(int kind) { return kind == VECTOR2 ? 2 : kind == VECTOR3 ? 3 : 4; }

bool Py_IsVector(Py *py, py_Ref value) { return value->type >= py->vectors[0] && value->type <= py->vectors[VECTOR_KINDS - 1]; }
int  Py_VectorKind(py_Ref vector) { return ((Vector *)py_touserdata(vector))->kind; }

void Py_NewVector(Py *py, int kind, const double *values, py_OutRef out) {
    Vector *v = py_newobject(out, py->vectors[kind], 0, sizeof *v);
    v->kind = kind;
    v->in_place = false;
    for (int i = 0; i < 4; i++) v->as.v[i] = i < parts_of(kind) ? values[i] : 0;
    if (kind == COLOR) for (int i = 0; i < 4; i++) v->as.v[i] = !(v->as.v[i] > 0) ? 0 : v->as.v[i] > 255 ? 255 : floor(v->as.v[i] + 0.5);
}

void Py_NewVectorView(Py *py, const ScriptView *view, py_OutRef out) {
    int kind = view->value_kind == FIELD_VEC2 ? VECTOR2 : view->value_kind == FIELD_VEC3 ? VECTOR3 : view->value_kind == FIELD_VEC4 ? VECTOR4 :
               view->value_kind == FIELD_QUAT ? QUATERNION : COLOR;
    Vector *v = py_newobject(out, py->vectors[kind], 0, sizeof *v);
    v->kind = kind;
    v->in_place = true;
    v->as.view = *view;
}

static bool read_part(Py *py, Vector *v, int i, double *out) {
    if (!v->in_place) { *out = v->as.v[i]; return true; }
    ScriptValue value;
    ScriptView sub;
    if (!H->view_get(py->vm, &v->as.view, i, &value, &sub)) return Py_ThrowHostError(py);
    *out = value.kind == SCRIPT_INTEGER ? (double)value.as.integer : value.as.number;
    return true;
}

const ScriptView *Py_VectorView(Py *py, py_Ref value) {
    if (!Py_IsVector(py, value)) return NULL;
    const Vector *v = py_touserdata(value);
    return v->in_place ? &v->as.view : NULL;
}

bool Py_VectorValues(Py *py, py_Ref vector, double *out) {
    Vector *v = py_touserdata(vector);
    for (int i = 0; i < 4; i++) out[i] = 0;
    for (int i = 0; i < parts_of(v->kind); i++) if (!read_part(py, v, i, &out[i])) return false;
    return true;
}

static bool write_part(Py *py, Vector *v, int i, double x) {
    if (!v->in_place) {
        v->as.v[i] = v->kind != COLOR ? x : !(x > 0) ? 0 : x > 255 ? 255 : floor(x + 0.5);
        return true;
    }
    return H->view_set(py->vm, &v->as.view, i, &(ScriptValue){ .kind = SCRIPT_NUMBER, .as.number = x }) || Py_ThrowHostError(py);
}

static bool is_number(py_Ref value) { return value->type == tp_int || value->type == tp_float; }
static double number(py_Ref value) { return value->type == tp_int ? (double)py_toint(value) : py_tofloat(value); }

bool Py_ReadParts(Py *py, py_Ref value, int kind, const char *what, double *out, int *given) {
    const char *names = Py_VectorParts[kind];
    int count = parts_of(kind);
    *given = 0;
    if (Py_IsVector(py, value)) {
        int other = Py_VectorKind(value);
        double v[4];
        if ((other == COLOR) != (kind == COLOR)) return TypeError("%s: expected a %s, not a %s", what, type_names[kind], type_names[other]);
        if (!Py_VectorValues(py, value, v)) return false;
        for (int i = 0; i < count && i < parts_of(other); i++) { out[i] = v[i]; *given |= 1 << i; }
        return true;
    }
    bool dict = py_isinstance(value, tp_dict), list = value->type == tp_list || value->type == tp_tuple;
    if (!dict && !list) return TypeError("%s: expected a %s, or a list or dict with its parts, not '%t'", what, type_names[kind], value->type);
    int length = value->type == tp_list ? py_list_len(value) : value->type == tp_tuple ? py_tuple_len(value) : 0;
    if (length > count) return TypeError("%s: a %s has %d parts, not %d", what, type_names[kind], count, length);
    for (int i = 0; i < count; i++) {
        py_TValue part = *py_None();
        if (list && i < length) part = *(value->type == tp_list ? py_list_getitem(value, i) : py_tuple_getitem(value, i));
        if (dict) {
            int found = py_dict_getitem_by_str(value, (char[]){ names[i], 0 });
            if (found < 0) return false;
            if (found) part = *py_retval();
        }
        if (py_isnone(&part)) continue;
        if (!is_number(&part)) return TypeError("%s.%c: expected a number, not '%t'", what, names[i], part.type);
        out[i] = number(&part);
        *given |= 1 << i;
    }
    return true;
}

// ---------- As an object ----------

// vector3(1, 2, 3), vector3(x=1), vector3(another), vector3([1, 2, 3])
static bool vector_new(int argc, py_Ref argv) {
    Py *py = py_of();
    int kind = 0;
    while (kind < VECTOR_KINDS - 1 && py->vectors[kind] != py_totype(argv)) kind++;
    double v[4] = { 0, 0, 0, kind == QUATERNION ? 1 : kind == COLOR ? 255 : 0 };
    if (!py_isnone(&argv[1]) && !is_number(&argv[1])) {
        int given;
        if (argc > 2 && !py_isnone(&argv[2])) return TypeError("%s: expected a number, not '%t'", type_names[kind], argv[1].type);
        if (!Py_ReadParts(py, &argv[1], kind, type_names[kind], v, &given)) return false;
    } else for (int i = 1; i < argc; i++) {
        if (py_isnone(&argv[i])) continue;
        if (!is_number(&argv[i])) return TypeError("%s: expected a number, not '%t'", type_names[kind], argv[i].type);
        v[i - 1] = number(&argv[i]);
    }
    py_TValue out;
    Py_NewVector(py, kind, v, &out);
    py_assign(py_retval(), &out);
    return true;
}

static int part_named(const Vector *v, const char *name) {
    const char *at = name[0] && !name[1] ? strchr(Py_VectorParts[v->kind], name[0]) : NULL;
    return at ? (int)(at - Py_VectorParts[v->kind]) : -1;
}

static bool give_part(Py *py, Vector *v, int i) {
    double x = 0;
    if (!read_part(py, v, i, &x)) return false;
    if (v->kind == COLOR) py_newint(py_retval(), (py_i64)x); else py_newfloat(py_retval(), x);
    return true;
}

static bool vector_getattribute(py_Ref self, py_Name name) {
    Vector *v = py_touserdata(self);
    int i = part_named(v, py_name2str(name));
    if (i >= 0) return give_part(py_of(), v, i);
    py_Ref method = py_tpfindname(self->type, name);
    if (!method) return AttributeError(self, name);
    if (method->type == tp_nativefunc) py_newboundmethod(py_retval(), self, method);
    else py_assign(py_retval(), method);
    return true;
}

static bool set_part(Vector *v, int i, py_Ref value) {
    if (!is_number(value)) return TypeError("%s.%c: expected a number, not '%t'", type_names[v->kind], Py_VectorParts[v->kind][i], value->type);
    return write_part(py_of(), v, i, number(value));
}

static bool vector_setattribute(py_Ref self, py_Name name, py_Ref value) {
    Vector *v = py_touserdata(self);
    int i = part_named(v, py_name2str(name));
    return i < 0 ? AttributeError(self, name) : set_part(v, i, value);
}

static bool vector_delattribute(py_Ref self, py_Name name) { (void)self; return TypeError("cannot delete '%n'", name); }

static bool part_at(const Vector *v, py_Ref key, int *i) {
    int count = parts_of(v->kind);
    if (key->type == tp_str) { *i = part_named(v, py_tostr(key)); return *i >= 0 || KeyError(key); }
    if (key->type != tp_int) return TypeError("a part of a %s goes by its name or number, not '%t'", type_names[v->kind], key->type);
    py_i64 n = py_toint(key);
    if (n < 0) n += count;
    if (n < 0 || n >= count) return IndexError("a %s has %d parts", type_names[v->kind], count);
    *i = (int)n;
    return true;
}

static bool vector_getitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    Vector *v = py_touserdata(argv);
    int i = 0;
    return part_at(v, &argv[1], &i) && give_part(py_of(), v, i);
}

static bool vector_setitem(int argc, py_Ref argv) {
    PY_CHECK_ARGC(3);
    Vector *v = py_touserdata(argv);
    int i = 0;
    if (!part_at(v, &argv[1], &i) || !set_part(v, i, &argv[2])) return false;
    py_newnone(py_retval());
    return true;
}

static bool vector_len(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    py_newint(py_retval(), parts_of(Py_VectorKind(argv)));
    return true;
}

static bool vector_bool(int argc, py_Ref argv) {              // there is one: "if hit.point"
    PY_CHECK_ARGC(1);
    (void)argv;
    py_newbool(py_retval(), true);
    return true;
}

static bool vector_iter(int argc, py_Ref argv) {              // x, y, z = position
    PY_CHECK_ARGC(1);
    Vector *v = py_touserdata(argv);
    double values[4];
    if (!Py_VectorValues(py_of(), argv, values)) return false;
    py_StackRef tuple = py_pushtmp();
    py_ObjectRef items = py_newtuple(tuple, parts_of(v->kind));
    for (int i = 0; i < parts_of(v->kind); i++) if (v->kind == COLOR) py_newint(&items[i], (py_i64)values[i]); else py_newfloat(&items[i], values[i]);
    if (!py_iter(tuple)) return false;
    py_pop();
    return true;
}

static bool vector_repr(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    double v[4];
    char text[160];
    int kind = Py_VectorKind(argv), n = snprintf(text, sizeof text, "%s(", type_names[kind]);
    if (!Py_VectorValues(py_of(), argv, v)) return false;
    for (int i = 0; i < parts_of(kind); i++) n += snprintf(text + n, sizeof text - (size_t)n, "%s%.6g", i ? ", " : "", v[i]);
    snprintf(text + n, sizeof text - (size_t)n, ")");
    py_newstr(py_retval(), text);
    return true;
}

// ---------- Calculating ----------

// The other side of an operator. 1: read, 0: this is not for vectors, -1: an exception. A number stands for
// all parts where that makes sense.
static int operand(Py *py, py_Ref value, int kind, bool numbers, double *out) {
    if (numbers && is_number(value)) { for (int i = 0; i < 4; i++) out[i] = number(value); return 1; }
    bool list = value->type == tp_list || value->type == tp_tuple;
    if (!list && !(Py_IsVector(py, value) && Py_VectorKind(value) == kind)) return 0;
    int given;
    if (!Py_ReadParts(py, value, kind, type_names[kind], out, &given)) return -1;
    return given == (1 << parts_of(kind)) - 1 ? 1 : (TypeError("a %s has %d parts", type_names[kind], parts_of(kind)), -1);
}

static bool give(int kind, const double *v) {
    py_TValue out;
    Py_NewVector(py_of(), kind, v, &out);
    py_assign(py_retval(), &out);
    return true;
}

static bool not_for_this(void) { py_newnotimplemented(py_retval()); return true; }

static bool calculate(int argc, py_Ref argv, char op) {
    PY_CHECK_ARGC(2);
    Py *py = py_of();
    int kind = Py_VectorKind(argv);
    double a[4], b[4], out[4] = { 0 };
    if (kind == COLOR || (kind == QUATERNION && op != '*')) return not_for_this();
    if (!Py_VectorValues(py, argv, a)) return false;
    if (kind == QUATERNION) {
        int other = Py_IsVector(py, &argv[1]) ? Py_VectorKind(&argv[1]) : -1;
        if (other != QUATERNION && other != VECTOR3) return not_for_this();
        if (!Py_VectorValues(py, &argv[1], b)) return false;
        if (other == QUATERNION)                              // first b, then a
            return give(QUATERNION, (double[]){ a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2],
                                                a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] });
        double tx = 2 * (a[1] * b[2] - a[2] * b[1]), ty = 2 * (a[2] * b[0] - a[0] * b[2]), tz = 2 * (a[0] * b[1] - a[1] * b[0]);
        return give(VECTOR3, (double[]){ b[0] + a[3] * tx + a[1] * tz - a[2] * ty, b[1] + a[3] * ty + a[2] * tx - a[0] * tz, b[2] + a[3] * tz + a[0] * ty - a[1] * tx });
    }
    int res = operand(py, &argv[1], kind, op == '*' || op == '/' || op == '\\', b);
    if (res <= 0) return res < 0 ? false : not_for_this();
    for (int i = 0; i < parts_of(kind); i++) {
        double divisor = op == '/' ? b[i] : a[i];
        if ((op == '/' || op == '\\') && divisor == 0) return ZeroDivisionError("division by zero");
        out[i] = op == '+' ? a[i] + b[i] : op == '-' ? a[i] - b[i] : op == '~' ? b[i] - a[i] : op == '*' ? a[i] * b[i] : op == '/' ? a[i] / b[i] : b[i] / a[i];
    }
    return give(kind, out);
}

static bool vector_add(int argc, py_Ref argv) { return calculate(argc, argv, '+'); }
static bool vector_sub(int argc, py_Ref argv) { return calculate(argc, argv, '-'); }
static bool vector_rsub(int argc, py_Ref argv) { return calculate(argc, argv, '~'); }
static bool vector_mul(int argc, py_Ref argv) { return calculate(argc, argv, '*'); }
static bool vector_div(int argc, py_Ref argv) { return calculate(argc, argv, '/'); }
static bool vector_rdiv(int argc, py_Ref argv) { return calculate(argc, argv, '\\'); }

static bool vector_neg(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    double v[4];
    int kind = Py_VectorKind(argv);
    if (kind == COLOR) return TypeError("a Color has no negative");
    if (!Py_VectorValues(py_of(), argv, v)) return false;
    return give(kind, (double[]){ -v[0], -v[1], -v[2], -v[3] });
}

static bool same(py_Ref argv, bool *out) {
    Py *py = py_of();
    double a[4], b[4];
    int given, kind = Py_VectorKind(argv), count = parts_of(kind);
    *out = false;
    bool list = argv[1].type == tp_list || argv[1].type == tp_tuple, dict = py_isinstance(&argv[1], tp_dict);
    if (!list && !dict && !(Py_IsVector(py, &argv[1]) && Py_VectorKind(&argv[1]) == kind)) return true;
    if ((list ? py_isinstance(&argv[1], tp_list) ? py_list_len(&argv[1]) : py_tuple_len(&argv[1]) : count) != count) return true;
    if (dict) {
        py_push(&argv[1]);
        if (!py_len(py_peek(-1))) return false;
        py_pop();
        if (py_toint(py_retval()) != count) return true;
    }
    if (!Py_VectorValues(py, argv, a)) return false;
    if (!Py_ReadParts(py, &argv[1], kind, type_names[kind], b, &given)) { py_clearexc(NULL); return true; }
    *out = given == (1 << count) - 1;
    for (int i = 0; i < count; i++) *out = *out && a[i] == b[i];
    return true;
}

static bool vector_eq(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    bool is;
    if (!same(argv, &is)) return false;
    py_newbool(py_retval(), is);
    return true;
}

static bool vector_ne(int argc, py_Ref argv) {
    PY_CHECK_ARGC(2);
    bool is;
    if (!same(argv, &is)) return false;
    py_newbool(py_retval(), !is);
    return true;
}

static double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }

static bool vector_copy(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    double v[4];
    return Py_VectorValues(py_of(), argv, v) && give(Py_VectorKind(argv), v);
}

static bool vector_length(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    double v[4];
    if (!Py_VectorValues(py_of(), argv, v)) return false;
    py_newfloat(py_retval(), sqrt(dot(v, v)));
    return true;
}

static bool vector_normalized(int argc, py_Ref argv) {
    PY_CHECK_ARGC(1);
    double v[4];
    if (!Py_VectorValues(py_of(), argv, v)) return false;
    double length = sqrt(dot(v, v));
    if (length > 0) for (int i = 0; i < 4; i++) v[i] /= length;
    return give(Py_VectorKind(argv), v);
}

static bool two(int argc, py_Ref argv, double *a, double *b) {
    PY_CHECK_ARGC(2);
    int kind = Py_VectorKind(argv), res;
    if (!Py_VectorValues(py_of(), argv, a)) return false;
    for (int i = 0; i < 4; i++) b[i] = 0;
    res = operand(py_of(), &argv[1], kind, false, b);
    return res > 0 || (res == 0 && TypeError("expected a %s, not '%t'", type_names[kind], argv[1].type));
}

static bool vector_dot(int argc, py_Ref argv) {
    double a[4], b[4];
    if (!two(argc, argv, a, b)) return false;
    py_newfloat(py_retval(), dot(a, b));
    return true;
}

static bool vector_distance(int argc, py_Ref argv) {
    double a[4], b[4];
    if (!two(argc, argv, a, b)) return false;
    for (int i = 0; i < 4; i++) a[i] -= b[i];
    py_newfloat(py_retval(), sqrt(dot(a, a)));
    return true;
}

static bool vector_cross(int argc, py_Ref argv) {
    double a[4], b[4];
    if (!two(argc, argv, a, b)) return false;
    return give(VECTOR3, (double[]){ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] });
}

static bool vector_lerp(int argc, py_Ref argv) {
    PY_CHECK_ARGC(3);
    double a[4], b[4], t;
    if (!two(2, argv, a, b) || !py_castfloat(&argv[2], &t)) return false;
    for (int i = 0; i < 4; i++) a[i] += (b[i] - a[i]) * t;
    return give(Py_VectorKind(argv), a);
}

// ---------- Opening ----------

bool Py_OpenVectors(Py *py) {
    static const char *const signatures[VECTOR_KINDS] = { "__new__(cls, x=None, y=None)", "__new__(cls, x=None, y=None, z=None)", "__new__(cls, x=None, y=None, z=None, w=None)",
                                                          "__new__(cls, x=None, y=None, z=None, w=None)", "__new__(cls, r=None, g=None, b=None, a=None)" };
    static const char *const functions[VECTOR_KINDS] = { "vector2", "vector3", "vector4", "quaternion", "color" };
    for (int kind = 0; kind < VECTOR_KINDS; kind++) {
        py_Type t = py->vectors[kind] = py_newtype(type_names[kind], tp_object, NULL, NULL);
        py_Ref type = py_tpobject(t);
        py_bind(type, signatures[kind], vector_new);
        py_bindmagic(t, __getitem__, vector_getitem);
        py_bindmagic(t, __setitem__, vector_setitem);
        py_bindmagic(t, __len__, vector_len);
        py_bindmagic(t, __bool__, vector_bool);
        py_bindmagic(t, __iter__, vector_iter);
        py_bindmagic(t, __repr__, vector_repr);
        py_bindmagic(t, __eq__, vector_eq);
        py_bindmagic(t, __ne__, vector_ne);
        py_bindmagic(t, __mul__, vector_mul);
        py_bindmethod(t, "copy", vector_copy);
        if (kind != COLOR) {
            py_bindmagic(t, __neg__, vector_neg);
            py_bindmethod(t, "length", vector_length);
            py_bindmethod(t, "normalized", vector_normalized);
            py_bindmethod(t, "dot", vector_dot);
        }
        if (kind < QUATERNION) {
            py_bindmagic(t, __add__, vector_add);
            py_bindmagic(t, __radd__, vector_add);
            py_bindmagic(t, __sub__, vector_sub);
            py_bindmagic(t, __rsub__, vector_rsub);
            py_bindmagic(t, __rmul__, vector_mul);
            py_bindmagic(t, __truediv__, vector_div);
            py_bindmagic(t, py_name("__rtruediv__"), vector_rdiv);
            py_bindmethod(t, "distance", vector_distance);
            py_bindmethod(t, "lerp", vector_lerp);
        }
        if (kind == VECTOR3) py_bindmethod(t, "cross", vector_cross);
        py_tphookattributes(t, vector_getattribute, vector_setattribute, vector_delattribute, NULL);
        py_tpsetfinal(t);
        py_setdict(pk_current_vm->builtins, py_name(type_names[kind]), type);
        py_setdict(pk_current_vm->builtins, py_name(functions[kind]), type);     // in place of Lua's, which make tables
    }
    return true;
}
