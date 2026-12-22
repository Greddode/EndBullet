#pragma once
// EndBullet for C++: include this in a script, and the engine is there under the names the other languages use.
//
//     #include <endbullet.hpp>
//     using namespace eb;
//
//     struct Spin : EntityScript {
//         float speed = 2;
//         void update(double dt) override { world.get<Transform>(entity)->position.y += speed * float(dt); }
//         EB_KEEP(speed)                     // still there when the code is built again while the game runs
//     };
//     EB_ENTITY_SCRIPT(Spin)
//
// One script for each .cpp file. What the engine refuses is thrown as eb::Error; a script that lets it out
// stops until the code is built again.
#include "eb_native.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace eb {

using Entity = EbEntity;                      // an entity's number
inline constexpr Entity no_entity = 0;

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

// ---------- Vectors ----------

struct Vector2 {
    float x = 0, y = 0;
    float length() const { return std::sqrt(dot(*this)); }
    float dot(Vector2 o) const { return x * o.x + y * o.y; }
    float distance(Vector2 o) const { return Vector2{ x - o.x, y - o.y }.length(); }
    Vector2 normalized() const { float l = length(); return l > 0 ? Vector2{ x / l, y / l } : *this; }
    Vector2 lerp(Vector2 o, float t) const { return { x + (o.x - x) * t, y + (o.y - y) * t }; }
    bool operator==(const Vector2 &) const = default;
};
struct Vector3 {
    float x = 0, y = 0, z = 0;
    float length() const { return std::sqrt(dot(*this)); }
    float dot(Vector3 o) const { return x * o.x + y * o.y + z * o.z; }
    float distance(Vector3 o) const { return Vector3{ x - o.x, y - o.y, z - o.z }.length(); }
    Vector3 cross(Vector3 o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
    Vector3 normalized() const { float l = length(); return l > 0 ? Vector3{ x / l, y / l, z / l } : *this; }
    Vector3 lerp(Vector3 o, float t) const { return { x + (o.x - x) * t, y + (o.y - y) * t, z + (o.z - z) * t }; }
    bool operator==(const Vector3 &) const = default;
};
struct Vector4 { float x = 0, y = 0, z = 0, w = 0; bool operator==(const Vector4 &) const = default; };
struct Quaternion {
    float x = 0, y = 0, z = 0, w = 1;
    // A turn by an angle in radians
    static Quaternion around(Vector3 axis, float angle) {
        axis = axis.normalized();
        float s = std::sin(angle / 2);
        return { axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2) };
    }
    bool operator==(const Quaternion &) const = default;
};
struct Color { uint8_t r = 0, g = 0, b = 0, a = 255; bool operator==(const Color &) const = default; };
struct Ray { Vector3 position, direction; };

constexpr Vector2 operator+(Vector2 a, Vector2 b) { return { a.x + b.x, a.y + b.y }; }
constexpr Vector2 operator-(Vector2 a, Vector2 b) { return { a.x - b.x, a.y - b.y }; }
constexpr Vector2 operator-(Vector2 a) { return { -a.x, -a.y }; }
constexpr Vector2 operator*(Vector2 a, float s) { return { a.x * s, a.y * s }; }
constexpr Vector2 operator*(float s, Vector2 a) { return a * s; }
constexpr Vector2 operator*(Vector2 a, Vector2 b) { return { a.x * b.x, a.y * b.y }; }
constexpr Vector2 operator/(Vector2 a, float s) { return { a.x / s, a.y / s }; }
constexpr Vector3 operator+(Vector3 a, Vector3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
constexpr Vector3 operator-(Vector3 a, Vector3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
constexpr Vector3 operator-(Vector3 a) { return { -a.x, -a.y, -a.z }; }
constexpr Vector3 operator*(Vector3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
constexpr Vector3 operator*(float s, Vector3 a) { return a * s; }
constexpr Vector3 operator*(Vector3 a, Vector3 b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
constexpr Vector3 operator/(Vector3 a, float s) { return { a.x / s, a.y / s, a.z / s }; }
template <class V> requires std::is_same_v<V, Vector2> || std::is_same_v<V, Vector3> V &operator+=(V &a, V b) { return a = a + b; }
template <class V> requires std::is_same_v<V, Vector2> || std::is_same_v<V, Vector3> V &operator-=(V &a, V b) { return a = a - b; }
template <class V> requires std::is_same_v<V, Vector2> || std::is_same_v<V, Vector3> V &operator*=(V &a, float s) { return a = a * s; }
template <class V> requires std::is_same_v<V, Vector2> || std::is_same_v<V, Vector3> V &operator/=(V &a, float s) { return a = a / s; }
constexpr Quaternion operator*(Quaternion a, Quaternion b) {                    // first b, then a
    return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
             a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
constexpr Vector3 operator*(Quaternion q, Vector3 v) {
    Vector3 t = { 2 * (q.y * v.z - q.z * v.y), 2 * (q.z * v.x - q.x * v.z), 2 * (q.x * v.y - q.y * v.x) };
    return { v.x + q.w * t.x + q.y * t.z - q.z * t.y, v.y + q.w * t.y + q.z * t.x - q.x * t.z, v.z + q.w * t.z + q.x * t.y - q.y * t.x };
}

// ---------- Values of any kind ----------

class Value;
class Object;
class Function;
namespace detail {
// A lambda, or an object with one operator()
template <class F> concept Functor = std::is_class_v<std::decay_t<F>> && !std::is_same_v<std::decay_t<F>, Function> && !std::is_same_v<std::decay_t<F>, Value> &&
                                     !std::is_same_v<std::decay_t<F>, Object> && requires { &std::decay_t<F>::operator(); };
struct Row; struct Kept; struct Callable;
struct Constant { const char *module, *name; operator int64_t() const; };         // Key::W
extern thread_local Entity being_made;
extern bool missing;                          // a hook the script does not have was called
}
inline constexpr std::nullopt_t nil = std::nullopt;

// Something that lives in the engine: a table of a Lua script, an inventory, a function. Copies are the same one.
class Object {
public:
    Object() = default;
    explicit operator bool() const { return kept != nullptr; }
    bool operator==(const Object &o) const;
    Value get(std::string_view name) const;
    Value get(int64_t index) const;           // as in Lua: lists count from 1
    void  set(std::string_view name, const Value &value) const;
    void  set(int64_t index, const Value &value) const;
    // Calls a function in it, with the object first (Lua's object:name(...)) if it is one of its class
    template <class... A> Value call(std::string_view name, const A &...args) const;
    // Calls the object itself, when it is a function
    template <class... A> Value operator()(const A &...args) const;

    std::shared_ptr<detail::Kept> kept;       // (the runtime's)
};

// A function for the engine to call: a lambda or anything else that can be called. It gets what it has
// parameters for: Events::on("door", [](Entity who, bool open) { ... })
class Function {
public:
    Function() = default;
    template <detail::Functor F> Function(F &&f);
    template <class R, class... A> Function(R (*f)(A...));
    Function(Object function) : object(std::move(function)) {}
    explicit operator bool() const { return callable || object; }

    std::shared_ptr<detail::Callable> callable;
    Object object;
};

// nil, a boolean, a number, a text, a table, an object or a function
class Value {
public:
    struct Table { std::vector<Value> list; std::map<std::string, Value, std::less<>> fields; std::map<int64_t, Value> others; };
    using Fields = std::initializer_list<std::pair<const std::string, Value>>;

    Value() = default;
    Value(std::nullopt_t) {}
    Value(bool v) : data(v) {}
    template <class N> requires (std::is_integral_v<N> && !std::is_same_v<N, bool>) Value(N v) : data(int64_t(v)) {}
    template <class N> requires std::is_floating_point_v<N> Value(N v) : data(double(v)) {}
    Value(const detail::Constant &v) : data(int64_t(v)) {}
    Value(const char *v) : data(std::string(v)) {}
    Value(std::string_view v) : data(std::string(v)) {}
    Value(std::string v) : data(std::move(v)) {}
    Value(Object v) { if (v) data = std::move(v); }
    Value(Function v) { if (v) data = std::move(v); }
    template <detail::Functor F> Value(F &&f) : Value(Function(std::forward<F>(f))) {}
    Value(Vector2 v); Value(Vector3 v); Value(Vector4 v); Value(Quaternion v); Value(Color v);
    template <class T> Value(const std::vector<T> &list) { Table t; for (const auto &v : list) t.list.push_back(Value(v)); data = std::make_shared<Table>(std::move(t)); }
    template <class T> Value(const std::optional<T> &v) { if (v) *this = Value(*v); }
    static Value list(std::initializer_list<Value> values) { Value v; v.make_table().list = values; return v; }
    static Value table(Fields fields) { Value v; v.make_table().fields = fields; return v; }        // Value::table({ { "hp", 5 }, { "name", "x" } })

    explicit operator bool() const { return !is_nil() && !(std::holds_alternative<bool>(data) && !std::get<bool>(data)); }      // as in Lua: only nil and false are not
    bool is_nil() const { return std::holds_alternative<std::monostate>(data); }
    bool is_boolean() const { return std::holds_alternative<bool>(data); }
    bool is_number() const { return std::holds_alternative<int64_t>(data) || std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_table() const { return std::holds_alternative<std::shared_ptr<Table>>(data); }
    bool is_object() const { return std::holds_alternative<Object>(data); }
    bool operator==(const Value &o) const;

    // The value as a T: an Error if it is something else. as<int>(), as<Vector3>(), as<std::vector<std::string>>()
    template <class T> T as() const;
    template <class T> T as(T otherwise) const { return is_nil() ? otherwise : as<T>(); }

    // Of a table or an object. What is not there is nil.
    Value operator[](std::string_view name) const;
    Value operator[](const char *name) const { return (*this)[std::string_view(name)]; }
    Value operator[](size_t index) const;     // of a list, from 0
    Value operator[](int index) const { return (*this)[size_t(index)]; }
    size_t size() const;                      // elements of a list
    void set(std::string_view name, const Value &value);
    void append(const Value &value) { make_table().list.push_back(value); }
    std::string text() const;                 // for the log

    std::variant<std::monostate, bool, int64_t, double, std::string, std::shared_ptr<Table>, Object, Function> data;
private:
    Table &make_table();
};

// ---------- Under the hood: values on their way ----------

namespace detail {

extern const EbHost *host;
extern EbVM *vm;
extern unsigned generation;                   // goes up with every attach: what was kept before is gone
[[noreturn]] void raise();                    // what the engine said, as an Error
[[noreturn]] void raise(const char *what, const char *got);
const char *kind_name(EbKind kind);

struct Kept {
    int object; unsigned from;
    Kept(int object) : object(object), from(generation) {}
    ~Kept();
    Kept(const Kept &) = delete;
};

struct Callable : std::enable_shared_from_this<Callable> { virtual ~Callable() = default; virtual bool call(const EbValue *args, int count) = 0; };

struct Row {                                  // text belongs to what it came from
    std::vector<EbValue> values;
    std::vector<Object> held;                 // there until the call is over
    std::vector<std::shared_ptr<Callable>> functions;
    void add(EbKind kind) { EbValue v{}; v.kind = kind; values.push_back(v); }
    void add_text(std::string_view s) { EbValue v{}; v.kind = EB_STRING; v.as.string = s.data() ? s.data() : ""; v.length = s.size(); values.push_back(v); }
    void add_number(double n) { EbValue v{}; v.kind = EB_NUMBER; v.as.number = n; values.push_back(v); }
    void add_integer(int64_t n) { EbValue v{}; v.kind = EB_INTEGER; v.as.integer = n; values.push_back(v); }
};

inline void put(Row &r, bool v) { EbValue e{}; e.kind = EB_BOOL; e.as.boolean = v; r.values.push_back(e); }
template <class N> requires (std::is_integral_v<N> && !std::is_same_v<N, bool>) void put(Row &r, N v) { r.add_integer(int64_t(v)); }
template <class N> requires std::is_floating_point_v<N> void put(Row &r, N v) { r.add_number(double(v)); }
inline void put(Row &r, std::string_view v) { r.add_text(v); }
inline void put(Row &r, const std::string &v) { r.add_text(v); }
inline void put(Row &r, const char *v) { r.add_text(v); }
void put(Row &r, Vector2 v); void put(Row &r, Vector3 v); void put(Row &r, Vector4 v); void put(Row &r, Quaternion v); void put(Row &r, Color v); void put(Row &r, const Ray &v);
void put(Row &r, const Object &v);
void put(Row &r, const Function &v);
void put(Row &r, const Value &v);
inline void put(Row &r, const Constant &v) { r.add_integer(int64_t(v)); }
template <Functor F> void put(Row &r, const F &v) { put(r, Function(v)); }
struct OfEntity { Entity entity; };           // no entity is nil
inline void put(Row &r, OfEntity v) { if (v.entity) r.add_integer(v.entity); else r.add(EB_NIL); }
template <class T> void put(Row &r, const std::optional<T> &v);
template <class T> void put(Row &r, const std::vector<T> &v);
template <class T> void put(Row &r, const std::map<std::string, T> &v);
template <class T> void put(Row &r, const std::optional<T> &v) { if (v) put(r, *v); else r.add(EB_NIL); }
template <class T> void put(Row &r, const std::vector<T> &v) {
    r.add(EB_TABLE);
    int64_t i = 1;
    for (const auto &item : v) { r.add_integer(i++); put(r, item); }
    r.add(EB_END);
}
template <class T> void put(Row &r, const std::map<std::string, T> &v) {
    r.add(EB_TABLE);
    for (const auto &[name, item] : v) { r.add_text(name); put(r, item); }
    r.add(EB_END);
}
struct Spread { const std::vector<Value> &values; };                              // each an argument of its own
void put(Row &r, Spread v);
template <class T> struct OrNil { const T &value; };                             // options with none set: nil
template <class T> OrNil(const T &) -> OrNil<T>;
template <class T> void put(Row &r, OrNil<T> v) {
    size_t from = r.values.size();
    put(r, v.value);
    for (size_t i = from + 2; i < r.values.size() - 1; i += 2) if (r.values[i].kind != EB_NIL) return;       // (after a table's start: name, value, name, value ...)
    r.values.resize(from);
    r.add(EB_NIL);
}
template <class T> void put_field(Row &r, const char *name, const T &v) { r.add_text(name); put(r, v); }

// From the engine
template <class T> struct Take;
template <class T> T take(const EbValue &v) { return Take<T>::take(v); }
int64_t     take_integer(const EbValue &v);
double      take_number(const EbValue &v);
Value       take_value(const EbValue &v, int depth = 0);
Object      take_object(const EbValue &v);
// Calls each(key, value) for all that is in a table; an Error if it is none
void        each_in(const EbValue &table, const std::function<void(const EbValue &, const EbValue &)> &each);

template <> struct Take<bool> { static bool take(const EbValue &v) { return v.kind == EB_BOOL ? v.as.boolean : v.kind != EB_NIL; } };
template <class N> requires (std::is_integral_v<N> && !std::is_same_v<N, bool>) struct Take<N> {
    static N take(const EbValue &v) {
        if constexpr (std::is_same_v<N, Entity>) if (v.kind == EB_NIL) return no_entity;
        return N(take_integer(v));
    }
};
template <class N> requires std::is_floating_point_v<N> struct Take<N> { static N take(const EbValue &v) { return N(take_number(v)); } };
template <> struct Take<std::string> { static std::string take(const EbValue &v) { if (v.kind != EB_STRING) raise("a text", kind_name(v.kind)); return { v.as.string, v.length }; } };
template <> struct Take<std::string_view> { static std::string_view take(const EbValue &v) { if (v.kind != EB_STRING) raise("a text", kind_name(v.kind)); return { v.as.string, v.length }; } };
template <> struct Take<Vector2> { static Vector2 take(const EbValue &v); };
template <> struct Take<Vector3> { static Vector3 take(const EbValue &v); };
template <> struct Take<Vector4> { static Vector4 take(const EbValue &v); };
template <> struct Take<Quaternion> { static Quaternion take(const EbValue &v); };
template <> struct Take<Color> { static Color take(const EbValue &v); };
template <> struct Take<Ray> { static Ray take(const EbValue &v); };
template <> struct Take<Value> { static Value take(const EbValue &v) { return take_value(v); } };
template <> struct Take<Function> { static Function take(const EbValue &v) { return Function(take_object(v)); } };
template <class T> requires std::is_base_of_v<Object, T> struct Take<T> { static T take(const EbValue &v) { T t; static_cast<Object &>(t) = take_object(v); return t; } };
template <class T> struct Take<std::optional<T>> { static std::optional<T> take(const EbValue &v) { if (v.kind == EB_NIL) return std::nullopt; return detail::take<T>(v); } };
template <class T> struct Take<std::vector<T>> {
    static std::vector<T> take(const EbValue &v) {
        std::vector<T> list;
        each_in(v, [&](const EbValue &key, const EbValue &item) {
            size_t i = size_t(take_integer(key));
            if (i < 1 || i > 100000000) return;
            if (list.size() < i) list.resize(i);
            list[i - 1] = detail::take<T>(item);
        });
        return list;
    }
};
template <class T> struct Take<std::map<std::string, T>> {
    static std::map<std::string, T> take(const EbValue &v) {
        std::map<std::string, T> map;
        each_in(v, [&](const EbValue &key, const EbValue &item) { if (key.kind == EB_STRING) map[std::string(key.as.string, key.length)] = detail::take<T>(item); });
        return map;
    }
};

inline constexpr EbValue nothing{};

template <class T> struct TakeResult { static T from(const EbValue *v, int count) { return take<T>(count > 0 ? v[0] : nothing); } };
template <> struct TakeResult<void> { static void from(const EbValue *, int) {} };
template <class... T> struct TakeResult<std::tuple<T...>> {
    template <size_t... I> static std::tuple<T...> all(const EbValue *v, int count, std::index_sequence<I...>) { return { take<T>(int(I) < count ? v[I] : nothing)... }; }
    static std::tuple<T...> from(const EbValue *v, int count) { return all(v, count, std::index_sequence_for<T...>()); }
};

struct Marked { int at; Marked(); ~Marked(); };             // what the engine gave since goes with it

inline void end_with_values(Row &r) { while (!r.values.empty() && r.values.back().kind == EB_NIL) r.values.pop_back(); }

template <class R> R call_kept(int function, const Row &row, bool live = false) {
    EbValue results[8]{};
    int count = 0;
    Marked mark;
    if (!host->call(vm, function, row.values.data(), int(row.values.size()), live, results, 8, &count)) raise();
    return TakeResult<R>::from(results, count);
}

// A function of the engine's, looked up when it is first called. live: what it gives is an object of the engine's.
struct EngineFunction {
    const char *module, *name; bool live = false;
    int kept = 0, self = 0; unsigned from = 0;
    void find();                                             // module "": a global; "world": of the world
    void find_in(const Object &object);
    template <class R, class... A> R call(const A &...args) {
        if (from != generation) find();
        Row row;
        if (self) { EbValue v{}; v.kind = EB_OBJECT; v.as.object = self; row.values.push_back(v); }
        (put(row, args), ...);
        end_with_values(row);
        return call_kept<R>(kept, row, live);
    }
    template <class R, class... A> R call_on(const Object &object, const A &...args) {
        if (!object) throw Error(std::string(name) + ": there is no object");
        if (from != generation) find_in(object);
        Row row;
        put(row, object);
        (put(row, args), ...);
        end_with_values(row);
        return call_kept<R>(kept, row, live);
    }
};

Value get_value(const Object &object, const EbValue &key);
template <class T> T get_field(const Object &object, const char *name) {
    if (!object) throw Error(std::string(name) + ": there is no object");
    Marked mark;
    EbValue key{}, value{};
    key.kind = EB_STRING; key.as.string = name; key.length = std::strlen(name);
    if (!host->get(vm, object.kept->object, &key, &value)) raise();
    return take<T>(value);
}
void set_row(const Object &object, const EbValue &key, const Row &row);
template <class T> void set_field(const Object &object, const char *name, const T &value) {
    Row row;
    put(row, value);
    EbValue key{};
    key.kind = EB_STRING; key.as.string = name; key.length = std::strlen(name);
    set_row(object, key, row);
}
Value call_object(const Object &object, const char *name, Row &row);              // name NULL: the object itself

void give(const Row &row);                                   // a callback's result

template <class F> struct Signature : Signature<decltype(&F::operator())> {};
template <class R, class... A> struct Signature<R(A...)> { using Result = R; using Arguments = std::tuple<std::decay_t<A>...>; };
template <class R, class... A> struct Signature<R (*)(A...)> : Signature<R(A...)> {};
template <class C, class R, class... A> struct Signature<R (C::*)(A...)> : Signature<R(A...)> {};
template <class C, class R, class... A> struct Signature<R (C::*)(A...) const> : Signature<R(A...)> {};
template <class C, class R, class... A> struct Signature<R (C::*)(A...) noexcept> : Signature<R(A...)> {};
template <class C, class R, class... A> struct Signature<R (C::*)(A...) const noexcept> : Signature<R(A...)> {};

template <class F> struct CallableOf final : Callable {
    F f;
    explicit CallableOf(F f) : f(std::move(f)) {}
    bool call(const EbValue *args, int count) override {
        using S = Signature<F>;
        auto values = TakeResult<typename S::Arguments>::from(args, count);
        if constexpr (std::is_void_v<typename S::Result>) std::apply(f, std::move(values));
        else { Row row; auto result = std::apply(f, std::move(values)); put(row, result); give(row); }
        return true;
    }
};
template <> struct TakeResult<std::tuple<>> { static std::tuple<> from(const EbValue *, int) { return {}; } };

uint32_t component_type(const char *name, size_t size, unsigned &from, uint32_t &type);
struct EntityList {
    Entity *entities = nullptr; int count = 0;
    EntityList(const char *const *types, int type_count);
    EntityList(EntityList &&o) noexcept : entities(std::exchange(o.entities, nullptr)), count(o.count) {}
    ~EntityList();
};

} // namespace detail

template <detail::Functor F> Function::Function(F &&f) : callable(std::make_shared<detail::CallableOf<std::decay_t<F>>>(std::forward<F>(f))) {}
template <class R, class... A> Function::Function(R (*f)(A...)) { if (f) callable = std::make_shared<detail::CallableOf<R (*)(A...)>>(f); }

template <class... A> Value Object::call(std::string_view name, const A &...args) const {
    detail::Row row;
    (detail::put(row, args), ...);
    return detail::call_object(*this, std::string(name).c_str(), row);
}
template <class... A> Value Object::operator()(const A &...args) const {
    detail::Row row;
    (detail::put(row, args), ...);
    return detail::call_object(*this, nullptr, row);
}

// ---------- Components ----------

// Text in a component: up to N - 1 bytes, the rest is cut off
template <size_t N> struct Text {
    char bytes[N];
    Text &operator=(std::string_view s) {
        size_t n = s.size() < N - 1 ? s.size() : N - 1;
        while (n < s.size() && n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;                // not through a character
        std::memmove(bytes, s.data(), n);
        std::memset(bytes + n, 0, N - n);
        return *this;
    }
    operator std::string_view() const { return { bytes, strnlen(bytes, N) }; }
    std::string str() const { return std::string(std::string_view(*this)); }
    bool operator==(std::string_view s) const { return std::string_view(*this) == s; }
};

// The entities that have all the components, with each of them: for (auto [entity, transform, spin] : world.each<Transform, Spin>())
template <class... T> class Each {
public:
    class Iterator {
    public:
        Iterator(const Each *each, int at) : each(each), at(at) { find(); }
        std::tuple<Entity, T &...> operator*() const { return { each->list.entities[at], *std::get<T *>(now)... }; }
        Iterator &operator++() { at++; find(); return *this; }
        bool operator!=(const Iterator &o) const { return at != o.at; }
    private:
        // Those that lost a component since the loop started are left out
        void find() {
            for (; at < each->list.count; at++) {
                now = { static_cast<T *>(detail::host->component(detail::vm, each->list.entities[at], each->types[index_of<T>()]))... };
                if ((std::get<T *>(now) && ...)) return;
            }
        }
        const Each *each; int at; std::tuple<T *...> now;
    };
    Each() : list(names, sizeof...(T)) {}
    Iterator begin() const { return { this, 0 }; }
    Iterator end() const { return { this, list.count }; }
private:
    template <class C> static constexpr size_t index_of() { size_t i = 0; bool found = false; ((std::is_same_v<C, T> ? void(found = true) : void(found ? 0 : i++)), ...); return i; }
    static inline const char *const names[] = { T::component_name... };
    static uint32_t type_of(const char *name, size_t size) { unsigned from = detail::generation - 1; uint32_t type = 0; return detail::component_type(name, size, from, type); }
    uint32_t types[sizeof...(T)] = { type_of(T::component_name, sizeof(T))... };
    detail::EntityList list;
};

} // namespace eb

#include "endbullet_api.hpp"                  // generated: every function of the engine

namespace eb {

// The game's world. Its other functions are in WorldFunctions (endbullet_api.hpp).
struct World : WorldFunctions {
    using WorldFunctions::has, WorldFunctions::remove, WorldFunctions::count;
    // An entity's component itself, nullptr if it has none. Do not hold on to it: components move when others are
    // added or removed.
    template <class T> T *get(Entity entity) const { return static_cast<T *>(detail::host->component(detail::vm, entity, type<T>())); }
    template <class T> bool has(Entity entity) const { return get<T>(entity) != nullptr; }
    // Adds one with its usual values, or gives the one there is
    template <class T> T &add(Entity entity) const {
        type<T>();
        if (!detail::host->add_component(detail::vm, entity, T::component_name)) detail::raise();
        return *get<T>(entity);
    }
    template <class T> T &add(Entity entity, const T &value) const { return add<T>(entity) = value; }
    template <class T> void remove(Entity entity) const { WorldFunctions::remove(entity, T::component_name); }
    template <class T> int64_t count() const { return WorldFunctions::count(T::component_name); }
    template <class... T> Each<T...> each() const { return {}; }
private:
    template <class T> static uint32_t type() {
        static unsigned from = 0;
        static uint32_t type = 0;
        return from == detail::generation ? type : detail::component_type(T::component_name, sizeof(T), from, type);
    }
};
inline constexpr World world{};

extern const struct LuaGlobals {              // what Lua scripts define: Lua["score"], Lua.set("score", 5), Lua.call("give", e)
    Value operator[](std::string_view name) const;
    void set(std::string_view name, const Value &value) const;
    template <class... A> Value call(std::string_view name, const A &...args) const {
        detail::Row row;
        (detail::put(row, args), ...);
        return detail::call_object(table(), std::string(name).c_str(), row);
    }
    Object table() const;
} Lua;

std::string to_text(const Value &value);
template <class T> requires requires(std::ostream &o, const T &v) { o << v; } std::string to_text(const T &value) { std::ostringstream o; o << value; return o.str(); }
void log(int level, const std::string &text);                // 0 info, 1 warning, 2 error
// Writes to the log, with spaces in between
template <class... A> void print(const A &...values) {
    std::string text;
    ((text += (text.empty() ? "" : " ") + to_text(values)), ...);
    log(0, text);
}

template <class T> T Value::as() const {
    if constexpr (std::is_same_v<T, Value>) return *this;
    else if constexpr (std::is_same_v<T, bool>) return bool(*this);
    else if constexpr (std::is_same_v<T, std::string>) {
        if (auto s = std::get_if<std::string>(&data)) return *s;
        throw Error("expected a text, not " + text());
    } else if constexpr (std::is_arithmetic_v<T>) {
        if (auto i = std::get_if<int64_t>(&data)) return T(*i);
        if (auto n = std::get_if<double>(&data)) return T(*n);
        throw Error("expected a number, not " + text());
    } else if constexpr (std::is_same_v<T, Object>) {
        if (auto o = std::get_if<Object>(&data)) return *o;
        throw Error("expected an object, not " + text());
    } else if constexpr (std::is_same_v<T, Vector2>) return { (*this)["x"].as<float>(), (*this)["y"].as<float>() };
    else if constexpr (std::is_same_v<T, Vector3>) return { (*this)["x"].as<float>(), (*this)["y"].as<float>(), (*this)["z"].as<float>() };
    else if constexpr (std::is_same_v<T, Vector4> || std::is_same_v<T, Quaternion>) return { (*this)["x"].as<float>(), (*this)["y"].as<float>(), (*this)["z"].as<float>(), (*this)["w"].as<float>() };
    else if constexpr (std::is_same_v<T, Color>) return { uint8_t((*this)["r"].as<int>()), uint8_t((*this)["g"].as<int>()), uint8_t((*this)["b"].as<int>()), uint8_t((*this)["a"].as<int>(255)) };
    else {
        T list;                               // a std::vector
        for (size_t i = 0; i < size(); i++) list.push_back((*this)[i].template as<typename T::value_type>());
        return list;
    }
}

// ---------- Entity scripts ----------

// What a script keeps when its code is built again
class State {
public:
    template <class T> void keep(std::string_view name, T &value) {
        std::string tag(name);
        if constexpr (std::is_same_v<T, std::string>) {
            tag += ":text";
            if (saving) state->save(state->context, tag.c_str(), value.data(), value.size());
            else if (size_t n; const void *p = state->load(state->context, tag.c_str(), &n)) value.assign(static_cast<const char *>(p), n);
        } else if constexpr (requires { typename T::value_type; value.resize(1); value.data(); }) {
            static_assert(std::is_trivially_copyable_v<typename T::value_type>, "EB_KEEP: a list can be kept when what is in it is plain data");
            tag += ":list" + std::to_string(sizeof(typename T::value_type));
            size_t n = 0;
            if (saving) state->save(state->context, tag.c_str(), value.data(), value.size() * sizeof(typename T::value_type));
            else if (const void *p = state->load(state->context, tag.c_str(), &n)) { value.resize(n / sizeof(typename T::value_type)); if (n) std::memcpy(value.data(), p, n); }
        } else {
            static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>, "EB_KEEP: plain values, std::string and std::vector of plain values can be kept");
            tag += std::is_floating_point_v<T> ? ":f" : std::is_integral_v<T> ? ":i" : ":";
            tag += std::to_string(sizeof(T));
            size_t n = 0;
            if (saving) state->save(state->context, tag.c_str(), &value, sizeof(T));
            else if (const void *p = state->load(state->context, tag.c_str(), &n); p && n == sizeof(T)) std::memcpy(static_cast<void *>(&value), p, n);
        }
    }
    template <class... T> void keep_all(const char *names, T &...values) {
        ([&] {
            while (*names == ' ' || *names == ',') names++;
            const char *end = names;
            while (*end && *end != ',') end++;
            keep(std::string_view(names, size_t(end - names)), values);
            names = end;
        }(), ...);
    }
    const EbState *state; bool saving;
};
#define EB_KEEP(...) void keep_state(::eb::State &state_) override { state_.keep_all(#__VA_ARGS__, __VA_ARGS__); }

namespace detail {
struct Registered { EbScript script; std::string file; Registered *next, *twin = nullptr; Registered(const char *file, EbScript script, Registered *&of_class); };
[[noreturn]] void two_of_one_name(const Registered &one);
template <class F> auto guarded(F &&f, decltype(f()) failed) noexcept -> decltype(f()) {
    try { return f(); }
    catch (const std::exception &e) { host->set_error(vm, e.what()); }
    catch (...) { host->set_error(vm, "something was thrown that is no std::exception"); }
    return failed;
}
int call_hook(EntityScript &script, std::string_view name, const EbValue *args, int count);
template <class T> struct ScriptOf {
    static_assert(std::is_base_of_v<EntityScript, T>, "EB_ENTITY_SCRIPT: the class has to extend eb::EntityScript");
    static inline Registered *of_class = nullptr;           // two files with a class of one name have this one and its functions in common
    static void *create(EbEntity entity) { return guarded([&]() -> void * { if (of_class && of_class->twin) two_of_one_name(*of_class); being_made = entity; return static_cast<EntityScript *>(new T()); }, nullptr); }
    static void destroy(void *self) { guarded([&] { delete static_cast<EntityScript *>(self); return true; }, false); }
    static int call(void *self, const char *name, const EbValue *args, int count) { return guarded([&] { return call_hook(*static_cast<EntityScript *>(self), name, args, count); }, int(EB_CALL_FAILED)); }
    static bool state(void *self, const EbState *state, bool saving) { return guarded([&] { State s{ state, saving }; static_cast<EntityScript *>(self)->keep_state(s); return true; }, false); }
};
} // namespace detail

} // namespace eb

// Makes a class the script of its file
#define EB_ENTITY_SCRIPT(Class) \
    static const ::eb::detail::Registered eb_script_of_this_file(__FILE__, { nullptr, ::eb::detail::ScriptOf<Class>::create, ::eb::detail::ScriptOf<Class>::destroy, \
                                                                             ::eb::detail::ScriptOf<Class>::call, ::eb::detail::ScriptOf<Class>::state }, ::eb::detail::ScriptOf<Class>::of_class);

#include "endbullet_components.hpp"           // written by the editor: every component of the game
