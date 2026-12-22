// The part of the C++ runtime that is compiled once for each project: values on their way to the engine and
// back, and the module the engine loads (eb_native.h).
#include "endbullet.hpp"

namespace eb {
namespace detail {

const EbHost *host;
EbVM *vm;
static void *language_state;
unsigned generation = 1;
thread_local Entity being_made;
bool missing;

void raise() { throw Error(host->error(vm)); }
void raise(const char *what, const char *got) { throw Error(std::string("expected ") + what + ", not " + got); }

const char *kind_name(EbKind kind) {
    static const char *const names[] = { "nothing", "a boolean", "a number", "a number", "a text", "an entity", "a table", "", "an object", "a function", "a function" };
    return names[kind];
}

Kept::~Kept() { if (from == generation && vm) host->drop(vm, object); }

Marked::Marked() : at(host->mark(vm)) {}
Marked::~Marked() { host->reset(vm, at); }

// ---------- To the engine ----------

static void put_part(Row &r, const char *name, double v) { r.add_text(name); r.add_number(v); }
void put(Row &r, Vector2 v) { r.add(EB_TABLE); put_part(r, "x", v.x); put_part(r, "y", v.y); r.add(EB_END); }
void put(Row &r, Vector3 v) { r.add(EB_TABLE); put_part(r, "x", v.x); put_part(r, "y", v.y); put_part(r, "z", v.z); r.add(EB_END); }
void put(Row &r, Vector4 v) { r.add(EB_TABLE); put_part(r, "x", v.x); put_part(r, "y", v.y); put_part(r, "z", v.z); put_part(r, "w", v.w); r.add(EB_END); }
void put(Row &r, Quaternion v) { put(r, Vector4{ v.x, v.y, v.z, v.w }); }
void put(Row &r, Color v) {
    r.add(EB_TABLE);
    put_field(r, "r", v.r); put_field(r, "g", v.g); put_field(r, "b", v.b); put_field(r, "a", v.a);
    r.add(EB_END);
}
void put(Row &r, const Ray &v) { r.add(EB_TABLE); put_field(r, "position", v.position); put_field(r, "direction", v.direction); r.add(EB_END); }

void put(Row &r, const Object &v) {
    if (!v) { r.add(EB_NIL); return; }
    if (v.kept->from != generation) throw Error("this object is from before the game was started again");
    EbValue e{};
    e.kind = EB_OBJECT;
    e.as.object = v.kept->object;
    r.values.push_back(e);
    r.held.push_back(v);
}

void put(Row &r, const Function &v) {
    if (v.object) { put(r, v.object); return; }
    if (!v.callable) { r.add(EB_NIL); return; }
    EbValue e{};
    e.kind = EB_CALLBACK;
    e.as.callback.function = v.callable.get();                       // hold keeps it, and it is the same one each time
    r.functions.push_back(v.callable);
    e.as.callback.state = language_state;
    r.values.push_back(e);
}

void put(Row &r, Spread v) { for (const Value &value : v.values) put(r, value); }

static int depth_of_put;
void put(Row &r, const Value &v) {
    struct Deeper { Deeper() { if (++depth_of_put > 64) { depth_of_put = 0; throw Error("a table cannot contain itself"); } } ~Deeper() { if (depth_of_put) depth_of_put--; } } deeper;
    std::visit([&](const auto &x) {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, std::monostate>) r.add(EB_NIL);
        else if constexpr (std::is_same_v<T, std::shared_ptr<Value::Table>>) {
            r.add(EB_TABLE);
            int64_t i = 1;
            for (const Value &item : x->list) { r.add_integer(i++); put(r, item); }
            for (const auto &[key, item] : x->others) { r.add_integer(key); put(r, item); }
            for (const auto &[key, item] : x->fields) { r.add_text(key); put(r, item); }
            r.add(EB_END);
        } else put(r, x);
    }, v.data);
}

// ---------- From the engine ----------

int64_t take_integer(const EbValue &v) {
    if (v.kind == EB_INTEGER) return v.as.integer;
    if (v.kind == EB_ENTITY) return v.as.entity;
    if (v.kind == EB_NUMBER) return int64_t(v.as.number);
    if (v.kind == EB_BOOL) return v.as.boolean;
    raise("a number", kind_name(v.kind));
}

double take_number(const EbValue &v) { return v.kind == EB_NUMBER ? v.as.number : double(take_integer(v)); }

Object take_object(const EbValue &v) {
    Object o;
    if (v.kind == EB_NIL) return o;
    if (v.kind != EB_OBJECT && v.kind != EB_FUNCTION && v.kind != EB_TABLE) raise("an object", kind_name(v.kind));
    o.kept = std::make_shared<Kept>(host->keep(vm, v.as.slot));
    return o;
}

void each_in(const EbValue &table, const std::function<void(const EbValue &, const EbValue &)> &each) {
    if (table.kind == EB_NIL) return;
    if (table.kind != EB_TABLE && table.kind != EB_OBJECT) raise("a table", kind_name(table.kind));
    int cursor = 0;
    EbValue key{}, value{};
    Marked mark;
    while (host->next(vm, table.as.slot, false, &cursor, &key, &value)) each(key, value);
}

Value take_value(const EbValue &v, int depth) {
    switch (v.kind) {
    case EB_NIL: case EB_END: return {};
    case EB_BOOL:     return v.as.boolean;
    case EB_INTEGER:  return v.as.integer;
    case EB_NUMBER:   return v.as.number;
    case EB_ENTITY:   return v.as.entity ? Value(v.as.entity) : Value();
    case EB_STRING:   return std::string(v.as.string, v.length);
    case EB_OBJECT:   return take_object(v);
    case EB_FUNCTION: case EB_CALLBACK: return Function(take_object(v));
    case EB_TABLE:    break;
    }
    if (depth > 32) throw Error("a table that contains itself cannot be copied");
    auto table = std::make_shared<Value::Table>();
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        Value x = take_value(item, depth + 1);
        if (key.kind == EB_STRING) table->fields.emplace(std::string(key.as.string, key.length), std::move(x));
        else if (key.kind == EB_INTEGER && key.as.integer == int64_t(table->list.size()) + 1) table->list.push_back(std::move(x));
        else if (key.kind == EB_INTEGER) table->others.emplace(key.as.integer, std::move(x));
    });
    // Those that came out of order
    for (auto next = table->others.find(int64_t(table->list.size()) + 1); next != table->others.end(); next = table->others.find(int64_t(table->list.size()) + 1)) {
        table->list.push_back(std::move(next->second));
        table->others.erase(next);
    }
    Value result;
    result.data = std::move(table);
    return result;
}

static void parts(const EbValue &v, const char *names, float *out) {
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind == EB_STRING && key.length == 1) for (int i = 0; names[i]; i++) if (names[i] == key.as.string[0]) out[i] = float(take_number(item));
    });
}
Vector2 Take<Vector2>::take(const EbValue &v) { float p[2] = {}; parts(v, "xy", p); return { p[0], p[1] }; }
Vector3 Take<Vector3>::take(const EbValue &v) { float p[3] = {}; parts(v, "xyz", p); return { p[0], p[1], p[2] }; }
Vector4 Take<Vector4>::take(const EbValue &v) { float p[4] = {}; parts(v, "xyzw", p); return { p[0], p[1], p[2], p[3] }; }
Quaternion Take<Quaternion>::take(const EbValue &v) { float p[4] = { 0, 0, 0, 1 }; parts(v, "xyzw", p); return { p[0], p[1], p[2], p[3] }; }
Color Take<Color>::take(const EbValue &v) { float p[4] = { 0, 0, 0, 255 }; parts(v, "rgba", p); return { uint8_t(p[0]), uint8_t(p[1]), uint8_t(p[2]), uint8_t(p[3]) }; }
Ray Take<Ray>::take(const EbValue &v) {
    Ray ray;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        if (std::strcmp(key.as.string, "position") == 0) ray.position = detail::take<Vector3>(item);
        if (std::strcmp(key.as.string, "direction") == 0) ray.direction = detail::take<Vector3>(item);
    });
    return ray;
}

// ---------- Functions and objects of the engine ----------

static EbValue text_key(const char *name) {
    EbValue key{};
    key.kind = EB_STRING;
    key.as.string = name;
    key.length = std::strlen(name);
    return key;
}

static std::vector<int> engine_functions;                    // kept ones, to let go of
static int keep_function(int slot) { int kept = host->keep(vm, slot); engine_functions.push_back(kept); return kept; }
static int world_object;                                     // kept
static int kept_global(const char *name) {
    EbValue v{};
    if (!host->global(vm, name, &v)) raise();
    if (v.kind != EB_TABLE && v.kind != EB_OBJECT && v.kind != EB_FUNCTION) throw Error(std::string("the engine has no ") + name);
    return host->keep(vm, v.as.slot);
}

void EngineFunction::find() {
    Marked mark;
    EbValue v{};
    bool of_world = std::strcmp(module, "world") == 0;
    self = 0;
    if (of_world) {
        if (!world_object) world_object = kept_global("world");
        self = world_object;
    }
    if (!module[0]) { kept = kept_global(name); engine_functions.push_back(kept); from = generation; return; }
    int table = of_world ? world_object : kept_global(module);
    EbValue key = text_key(name);
    bool ok = host->get(vm, table, &key, &v);
    if (!of_world) host->drop(vm, table);
    if (!ok) raise();
    if (v.kind != EB_FUNCTION) throw Error(std::string("the engine has no ") + module + "." + name + ": build the scripts again");
    kept = keep_function(v.as.slot);
    from = generation;
}

void EngineFunction::find_in(const Object &object) {
    Marked mark;
    EbValue v{}, key = text_key(name);
    if (!host->get(vm, object.kept->object, &key, &v)) raise();
    if (v.kind != EB_FUNCTION) throw Error(std::string("the object has no function ") + name);
    kept = keep_function(v.as.slot);
    from = generation;
}

Constant::operator int64_t() const {
    static std::map<std::pair<std::string_view, std::string_view>, int64_t> known;
    auto [at, fresh] = known.try_emplace({ module, name }, 0);
    if (fresh) {
        Marked mark;
        EbValue v{}, key = text_key(name);
        int table = kept_global(module);
        bool ok = host->get(vm, table, &key, &v);
        host->drop(vm, table);
        if (!ok) { known.erase(at); raise(); }
        at->second = take_integer(v);
    }
    return at->second;
}

Value get_value(const Object &object, const EbValue &key) {
    if (!object) throw Error("there is no object to read from");
    Marked mark;
    EbValue v{};
    if (!host->get(vm, object.kept->object, &key, &v)) raise();
    return take_value(v);
}

void set_row(const Object &object, const EbValue &key, const Row &row) {
    if (!object) throw Error("there is no object to write to");
    if (!host->set(vm, object.kept->object, &key, row.values.data(), int(row.values.size()))) raise();
}

Value call_object(const Object &object, const char *name, Row &arguments) {
    if (!object) throw Error(std::string(name ? name : "a function") + ": there is no object to call it on");
    Marked mark;
    Row row;
    int function = object.kept->object;
    if (name) {
        EbValue v{}, key = text_key(name);
        if (!host->get(vm, function, &key, &v)) raise();
        if (v.kind != EB_FUNCTION) throw Error(std::string("there is no function called ") + name);
        if (v.length & 2) put(row, object);                  // SCRIPT_METHOD: it wants its object first
        function = host->keep(vm, v.as.slot);
    }
    struct Drop { int function; ~Drop() { if (function) host->drop(vm, function); } } drop{ name ? function : 0 };
    row.values.insert(row.values.end(), arguments.values.begin(), arguments.values.end());
    return call_kept<Value>(function, row);
}

void give(const Row &row) { if (!host->give(vm, row.values.data(), int(row.values.size()))) raise(); }

uint32_t component_type(const char *name, size_t size, unsigned &from, uint32_t &type) {
    type = host->component_type(vm, name, size);
    if (!type) raise();
    from = generation;
    return type;
}

EntityList::EntityList(const char *const *types, int type_count) {
    count = host->entities(vm, types, type_count, &entities);
    if (count < 0) raise();
}
EntityList::~EntityList() { if (entities) host->free_entities(entities); }

} // namespace detail

// ---------- Object and Value ----------

bool Object::operator==(const Object &o) const {
    if (kept == o.kept) return true;
    if (!kept || !o.kept) return false;
    detail::Marked mark;
    using detail::host, detail::vm;
    return host->identity(vm, host->slot_of(vm, kept->object)) == host->identity(vm, host->slot_of(vm, o.kept->object));
}
static EbValue key_of(std::string_view name) { EbValue key{}; key.kind = EB_STRING; key.as.string = name.data(); key.length = name.size(); return key; }
static EbValue key_of(int64_t index) { EbValue key{}; key.kind = EB_INTEGER; key.as.integer = index; return key; }
Value Object::get(std::string_view name) const { return detail::get_value(*this, key_of(name)); }
Value Object::get(int64_t index) const { return detail::get_value(*this, key_of(index)); }
void Object::set(std::string_view name, const Value &value) const { detail::Row row; detail::put(row, value); detail::set_row(*this, key_of(name), row); }
void Object::set(int64_t index, const Value &value) const { detail::Row row; detail::put(row, value); detail::set_row(*this, key_of(index), row); }

Value::Value(Vector2 v) : Value(table({ { "x", v.x }, { "y", v.y } })) {}
Value::Value(Vector3 v) : Value(table({ { "x", v.x }, { "y", v.y }, { "z", v.z } })) {}
Value::Value(Vector4 v) : Value(table({ { "x", v.x }, { "y", v.y }, { "z", v.z }, { "w", v.w } })) {}
Value::Value(Quaternion v) : Value(Vector4{ v.x, v.y, v.z, v.w }) {}
Value::Value(Color v) : Value(table({ { "r", v.r }, { "g", v.g }, { "b", v.b }, { "a", v.a } })) {}

Value::Table &Value::make_table() {
    auto t = std::get_if<std::shared_ptr<Table>>(&data);
    if (!t) { data = std::make_shared<Table>(); t = std::get_if<std::shared_ptr<Table>>(&data); }
    else if (t->use_count() > 1) *t = std::make_shared<Table>(**t);               // a copy of a Value is a copy
    return **t;
}
void Value::set(std::string_view name, const Value &value) {
    if (auto o = std::get_if<Object>(&data)) o->set(name, value);
    else make_table().fields.insert_or_assign(std::string(name), value);
}
Value Value::operator[](std::string_view name) const {
    if (auto o = std::get_if<Object>(&data)) return o->get(name);
    if (auto t = std::get_if<std::shared_ptr<Table>>(&data)) { auto at = (*t)->fields.find(name); return at == (*t)->fields.end() ? Value() : at->second; }
    if (is_nil()) return {};
    throw Error("expected a table to look up " + std::string(name) + " in, not " + text());
}
Value Value::operator[](size_t index) const {
    if (auto o = std::get_if<Object>(&data)) return o->get(int64_t(index) + 1);
    if (auto t = std::get_if<std::shared_ptr<Table>>(&data)) return index < (*t)->list.size() ? (*t)->list[index] : Value();
    if (is_nil()) return {};
    throw Error("expected a list, not " + text());
}
size_t Value::size() const {
    if (auto t = std::get_if<std::shared_ptr<Table>>(&data)) return (*t)->list.size();
    if (auto o = std::get_if<Object>(&data)) { detail::Marked mark; return size_t(detail::host->length(detail::vm, detail::host->slot_of(detail::vm, o->kept->object))); }
    return 0;
}
bool Value::operator==(const Value &o) const {
    if (is_number() && o.is_number()) return as<double>() == o.as<double>();
    if (data.index() != o.data.index()) return false;
    return std::visit([&](const auto &x) {
        using T = std::decay_t<decltype(x)>;
        const auto &y = std::get<T>(o.data);
        if constexpr (std::is_same_v<T, std::shared_ptr<Table>>) return x == y || (x->list == y->list && x->fields == y->fields && x->others == y->others);
        else if constexpr (std::is_same_v<T, Function>) return x.callable == y.callable && x.object == y.object;
        else return x == y;
    }, data);
}
std::string Value::text() const {
    return std::visit([](const auto &x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, std::monostate>) return "nil";
        else if constexpr (std::is_same_v<T, bool>) return x ? "true" : "false";
        else if constexpr (std::is_same_v<T, std::string>) return x;
        else if constexpr (std::is_arithmetic_v<T>) { std::ostringstream o; o << x; return o.str(); }
        else if constexpr (std::is_same_v<T, Object>) return "an object";
        else if constexpr (std::is_same_v<T, Function>) return "a function";
        else {
            std::string s = "{";
            for (const Value &v : x->list) s += (s.size() > 1 ? ", " : "") + v.text();
            for (const auto &[k, v] : x->fields) s += (s.size() > 1 ? ", " : "") + k + " = " + v.text();
            return s + "}";
        }
    }, data);
}

std::string to_text(const Value &value) { return value.text(); }
void log(int level, const std::string &text) { detail::host->log(level, text.c_str()); }

const LuaGlobals Lua;
Object LuaGlobals::table() const {
    static std::shared_ptr<detail::Kept> kept;
    if (!kept || kept->from != detail::generation) { detail::Marked mark; kept = std::make_shared<detail::Kept>(detail::kept_global("_G")); }
    Object o;
    o.kept = kept;
    return o;
}
Value LuaGlobals::operator[](std::string_view name) const { return table().get(name); }
void LuaGlobals::set(std::string_view name, const Value &value) const { table().set(name, value); }

// ---------- The module ----------

namespace detail {

static Registered *first;
Registered::Registered(const char *path, EbScript made, Registered *&of_class) : script(made), file(path), next(first) {
    // The engine calls it as the project does: assets/scripts/spin.cpp
    for (char &c : file) if (c == '\\') c = '/';
    const std::string project = EB_PROJECT_FOLDER "/";
    if (file.compare(0, project.size(), project) == 0) file.erase(0, project.size());
    else if (size_t at = file.find("/assets/"); at != std::string::npos) file.erase(0, at + 1);
    script.file = file.c_str();
    first = this;
    twin = of_class;
    of_class = this;
}
void two_of_one_name(const Registered &one) {
    throw Error("the scripts " + one.twin->file + " and " + one.file + " have a class of the same name: give one of them another name");
}

struct Held { std::shared_ptr<Callable> callable; };

static int script_count() { int n = 0; for (Registered *r = first; r; r = r->next) n++; return n; }
static const EbScript *script_at(int i) { Registered *r = first; while (r && i--) r = r->next; return r ? &r->script : nullptr; }
static void attach(EbVM *to, void *state) { vm = to; language_state = state; world_object = 0; generation++; }
static void detach(EbVM *from) {
    for (int function : engine_functions) host->drop(from, function);
    engine_functions.clear();
    if (world_object) host->drop(from, world_object);
    world_object = 0;
    generation++;                                            // what else was kept is not to be dropped any more
    vm = nullptr;
}
static void *hold(void *function) { return guarded([&]() -> void * { return new Held{ static_cast<Callable *>(function)->shared_from_this() }; }, nullptr); }
static void release(void *held) { guarded([&] { delete static_cast<Held *>(held); return true; }, false); }
static bool call_held(void *held, const EbValue *args, int count) {
    return guarded([&] { auto callable = static_cast<Held *>(held)->callable; return callable->call(args, count); }, false);       // (it may let go of itself)
}
static const EbModule module = { EB_NATIVE_VERSION, script_count, script_at, attach, detach, hold, release, call_held };

} // namespace detail
} // namespace eb

#ifdef _WIN32
#define EB_EXPORT __declspec(dllexport)
#else
#define EB_EXPORT __attribute__((visibility("default")))
#endif
extern "C" EB_EXPORT const EbModule *EbNative_Open(const EbHost *host) {
    eb::detail::host = host;
    return &eb::detail::module;
}
