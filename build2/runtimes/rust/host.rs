//! The border: values on their way to the engine and back, and the module that the engine loads
use crate::ffi::*;
use crate::math::*;
use crate::script::{self, Entity};
pub use crate::value::IntoFunction;
use crate::value::{Callable, Constant, Function, Object, Table, Value};
use std::any::Any;
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, HashMap};
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::panic::{catch_unwind, AssertUnwindSafe, Location};
use std::ptr::{null, null_mut};
use std::rc::Rc;

struct Globals {
    host: Cell<*const Host>,
    vm: Cell<*mut Vm>,
    state: Cell<*mut c_void>,                                // goes with every callback
    generation: Cell<u32>,                                   // goes up with every attach: what was kept before is gone
    world: Cell<c_int>,                                      // kept
    functions: RefCell<Vec<c_int>>,                          // kept ones, to let go of
    constants: RefCell<HashMap<(&'static str, &'static str), i64>>,
    project: Cell<&'static str>,
}
// Used on the game's thread only: engine() sees to that
unsafe impl Sync for Globals {}
unsafe impl Send for Globals {}
static G: std::sync::OnceLock<Globals> = std::sync::OnceLock::new();
fn g() -> &'static Globals {
    G.get_or_init(|| Globals {
        host: Cell::new(null()), vm: Cell::new(null_mut()), state: Cell::new(null_mut()), generation: Cell::new(1), world: Cell::new(0),
        functions: RefCell::default(), constants: RefCell::default(), project: Cell::new(""),
    })
}
thread_local! { static GAME_THREAD: Cell<bool> = const { Cell::new(false) }; }

#[track_caller]
fn engine() -> (&'static Host, *mut Vm) {
    if !GAME_THREAD.with(Cell::get) { panic!("the engine can only be used on the game's own thread"); }
    let g = g();
    if g.vm.get().is_null() { panic!("the engine cannot be used before the game runs"); }
    (unsafe { &*g.host.get() }, g.vm.get())
}
pub(crate) fn generation() -> u32 { g().generation.get() }

fn c_text(s: &str) -> CString { CString::new(s.replace('\0', " ")).unwrap_or_default() }
unsafe fn from_c(s: *const c_char) -> String { if s.is_null() { String::new() } else { CStr::from_ptr(s).to_string_lossy().into_owned() } }

/// Panics with what the engine said
#[track_caller]
fn refused() -> ! {
    let (host, vm) = engine();
    let message = unsafe { from_c((host.error)(vm)) };
    panic!("{message}")
}

pub fn log(level: i32, text: &str) {
    let host = g().host.get();
    let text = c_text(text);
    if !host.is_null() { unsafe { ((*host).log)(level, text.as_ptr()) } }
}

fn kind_name(kind: c_int) -> &'static str {
    match kind { NIL => "nothing", BOOL => "a boolean", INTEGER | NUMBER => "a number", STRING => "a text", ENTITY => "an entity", TABLE => "a table", OBJECT => "an object", _ => "a function" }
}
fn wrong(what: &str, got: c_int) -> ! { panic!("expected {what}, not {}", kind_name(got)) }

/// An object or function of the engine's, there for as long as this is
pub struct Kept { object: c_int, from: u32 }
impl Kept {
    fn of_slot(slot: c_int) -> Kept { let (host, vm) = engine(); Kept { object: unsafe { (host.keep)(vm, slot) }, from: generation() } }
}
impl Drop for Kept {
    fn drop(&mut self) {
        let g = g();
        if self.from == g.generation.get() && !g.vm.get().is_null() { unsafe { ((*g.host.get()).drop)(g.vm.get(), self.object) } }
    }
}
fn object_of(o: &Object) -> c_int {
    match &o.kept {
        Some(k) if k.from == generation() => k.object,
        Some(_) => panic!("this object is from before the game was started again"),
        None => panic!("there is no object"),
    }
}

/// What the engine gave since goes with it
struct Marked(c_int);
impl Marked { fn new() -> Marked { let (host, vm) = engine(); Marked(unsafe { (host.mark)(vm) }) } }
impl Drop for Marked { fn drop(&mut self) { let g = g(); if !g.vm.get().is_null() { unsafe { ((*g.host.get()).reset)(g.vm.get(), self.0) } } } }

// ---------- To the engine ----------

/// Values for one call. Text and objects belong to what they came from, which is there until the call is over.
#[derive(Default)]
pub struct Row { values: Vec<RawValue>, objects: Vec<Object>, functions: Vec<Function>, depth: u32 }
impl Row {
    fn add(&mut self, kind: c_int, as_: As, length: usize) { self.values.push(RawValue { kind, as_, length }); }
    pub fn nil(&mut self) { self.values.push(NOTHING); }
    pub fn integer(&mut self, v: i64) { self.add(INTEGER, As { integer: v }, 0); }
    pub fn number(&mut self, v: f64) { self.add(NUMBER, As { number: v }, 0); }
    pub fn text(&mut self, v: &str) { self.add(STRING, As { string: v.as_ptr().cast() }, v.len()); }
    pub fn start(&mut self) {
        self.depth += 1;
        if self.depth > 64 { panic!("a table nested too deeply"); }
        self.add(TABLE, NOTHING.as_, 0);
    }
    pub fn end(&mut self) { self.depth -= 1; self.add(END, NOTHING.as_, 0); }
    pub fn field(&mut self, name: &'static str, v: &dyn Give) { self.text(name); v.put(self); }
}

/// What can be given to the engine
pub trait Give { fn put(&self, row: &mut Row); }
impl Give for () { fn put(&self, r: &mut Row) { r.nil() } }
impl Give for bool { fn put(&self, r: &mut Row) { r.add(BOOL, As { boolean: *self }, 0) } }
impl Give for str { fn put(&self, r: &mut Row) { r.text(self) } }
impl Give for String { fn put(&self, r: &mut Row) { r.text(self) } }
impl Give for Entity { fn put(&self, r: &mut Row) { if self.is_some() { r.integer(self.0 as i64) } else { r.nil() } } }
impl Give for Constant { fn put(&self, r: &mut Row) { r.integer(self.value()) } }
impl<T: Give + ?Sized> Give for &T { fn put(&self, r: &mut Row) { (**self).put(r) } }
impl<T: Give> Give for Option<T> { fn put(&self, r: &mut Row) { match self { Some(v) => v.put(r), None => r.nil() } } }
impl<T: Give> Give for [T] { fn put(&self, r: &mut Row) { r.start(); for (i, v) in self.iter().enumerate() { r.integer(i as i64 + 1); v.put(r); } r.end(); } }
impl<T: Give> Give for Vec<T> { fn put(&self, r: &mut Row) { self.as_slice().put(r) } }
impl<T: Give> Give for BTreeMap<String, T> { fn put(&self, r: &mut Row) { r.start(); for (k, v) in self { r.text(k); v.put(r); } r.end(); } }
macro_rules! give_numbers { ($($t:ty)*, $f:ident, $as_:ty) => { $(impl Give for $t { fn put(&self, r: &mut Row) { r.$f(*self as $as_) } })* }; }
give_numbers!(i8 i16 i32 i64 isize u8 u16 u32 usize, integer, i64);
give_numbers!(f32 f64, number, f64);
macro_rules! give_parts { ($($t:ident $($p:ident)+;)*) => { $(impl Give for $t { fn put(&self, r: &mut Row) { r.start(); $(r.field(stringify!($p), &self.$p);)+ r.end(); } })* }; }
give_parts! { Vector2 x y; Vector3 x y z; Vector4 x y z w; Quaternion x y z w; Color r g b a; Ray position direction; }
impl Give for Object {
    fn put(&self, r: &mut Row) {
        if self.is_none() { return r.nil(); }
        r.add(OBJECT, As { slot: object_of(self) }, 0);
        r.objects.push(self.clone());
    }
}
impl Give for Function {
    fn put(&self, r: &mut Row) {
        match &self.callable {
            // hold keeps it, and it is the same one each time
            Some(c) => { r.add(CALLBACK, As { callback: Callback { function: Rc::as_ptr(c).cast(), state: g().state.get() } }, 0); r.functions.push(self.clone()); }
            None => self.object.put(r),
        }
    }
}

/// A list of values of any kind for one call: `(1, "two", entity)`, or a single one
pub trait IntoArguments { fn into_arguments(self) -> Vec<Value>; }
impl IntoArguments for Vec<Value> { fn into_arguments(self) -> Vec<Value> { self } }
impl IntoArguments for () { fn into_arguments(self) -> Vec<Value> { Vec::new() } }
macro_rules! single_arguments { ($($t:ty)*) => { $(impl IntoArguments for $t { fn into_arguments(self) -> Vec<Value> { vec![self.into()] } })* }; }
single_arguments!(bool i32 i64 u32 f32 f64 &str String Entity Vector2 Vector3 Color Value &Value Object Function);
macro_rules! tuple_arguments {
    ($($t:ident $i:tt),+) => { impl<$($t: Into<Value>),+> IntoArguments for ($($t,)+) { fn into_arguments(self) -> Vec<Value> { vec![$(self.$i.into()),+] } } };
}
tuple_arguments!(A 0);
tuple_arguments!(A 0, B 1);
tuple_arguments!(A 0, B 1, C 2);
tuple_arguments!(A 0, B 1, C 2, D 3);
tuple_arguments!(A 0, B 1, C 2, D 3, E 4);
tuple_arguments!(A 0, B 1, C 2, D 3, E 4, F 5);
tuple_arguments!(A 0, B 1, C 2, D 3, E 4, F 5, H 6);
tuple_arguments!(A 0, B 1, C 2, D 3, E 4, F 5, H 6, I 7);

// What parameters take. A number may be any type of number, a text any type of text.
pub trait Number: Give {}
pub trait MaybeNumber: Give {}
pub trait Integer: Give {}
pub trait MaybeInteger: Give {}
pub trait Str: Give {}
pub trait MaybeStr: Give {}
macro_rules! kinds { ($($kind:ident: $($t:ty)*;)*) => { $($(impl $kind for $t {})*)* }; }
kinds! {
    Number: f32 f64 i8 i16 i32 i64 u8 u16 u32 usize;
    MaybeNumber: f32 f64 i32 i64 u32 usize Option<f64>;
    Integer: i8 i16 i32 i64 isize u8 u16 u32 usize Constant;
    MaybeInteger: i32 i64 u32 usize Constant Option<i64>;
    Str: &str String &String;
    MaybeStr: &str String &String Option<&str> Option<String>;
}

// ---------- From the engine ----------

pub fn argument(values: &[RawValue], i: usize) -> &RawValue { static NONE: Shared = Shared(NOTHING); values.get(i).unwrap_or(&NONE.0) }
struct Shared(RawValue);
unsafe impl Sync for Shared {}

/// What can come from the engine
pub trait Take: Sized { fn take(v: &RawValue) -> Self; }

pub fn take_integer(v: &RawValue) -> i64 {
    unsafe {
        match v.kind { INTEGER => v.as_.integer, ENTITY => v.as_.entity as i64, NUMBER => v.as_.number as i64, BOOL => v.as_.boolean as i64, _ => wrong("a number", v.kind) }
    }
}
pub fn take_number(v: &RawValue) -> f64 { if v.kind == NUMBER { unsafe { v.as_.number } } else { take_integer(v) as f64 } }
fn text_of(v: &RawValue) -> String {
    if v.kind != STRING || v.length == 0 { return String::new(); }
    String::from_utf8_lossy(unsafe { std::slice::from_raw_parts(v.as_.string.cast(), v.length) }).into_owned()
}
fn take_object(v: &RawValue) -> Object {
    match v.kind { NIL => Object::default(), OBJECT | FUNCTION | TABLE => Object { kept: Some(Rc::new(Kept::of_slot(unsafe { v.as_.slot }))) }, _ => wrong("an object", v.kind) }
}
pub fn each_in(table: &RawValue, mut each: impl FnMut(&RawValue, &RawValue)) {
    if table.kind == NIL { return; }
    if table.kind != TABLE && table.kind != OBJECT { wrong("a table", table.kind) }
    let (host, vm) = engine();
    let _mark = Marked::new();
    let (mut cursor, mut key, mut value) = (0, NOTHING, NOTHING);
    while unsafe { (host.next)(vm, table.as_.slot, false, &mut cursor, &mut key, &mut value) } { each(&key, &value); }
}
/// The fields of a record
pub fn each_field(table: &RawValue, mut each: impl FnMut(&str, &RawValue)) { each_in(table, |key, v| if key.kind == STRING { each(&text_of(key), v) }); }

fn take_value(v: &RawValue, depth: u32) -> Value {
    unsafe {
        match v.kind {
            BOOL => return Value::Bool(v.as_.boolean),
            INTEGER => return Value::Integer(v.as_.integer),
            NUMBER => return Value::Number(v.as_.number),
            ENTITY => return Entity(v.as_.entity).into(),
            STRING => return Value::Text(text_of(v)),
            OBJECT => return Value::Object(take_object(v)),
            FUNCTION | CALLBACK => return Value::Function(Function::take(v)),
            TABLE => {}
            _ => return Value::Nil,
        }
    }
    if depth > 32 { panic!("a table that contains itself cannot be copied"); }
    let mut t = Table::default();
    each_in(v, |key, item| {
        let item = take_value(item, depth + 1);
        if key.kind == STRING { t.fields.insert(text_of(key), item); } else if key.kind == INTEGER { t.others.insert(take_integer(key), item); }
    });
    while let Some(next) = t.others.remove(&(t.list.len() as i64 + 1)) { t.list.push(next); }
    Value::Table(t)
}

impl Take for () { fn take(_: &RawValue) {} }
impl Take for bool { fn take(v: &RawValue) -> bool { match v.kind { NIL => false, BOOL => unsafe { v.as_.boolean }, _ => true } } }
impl Take for String {
    fn take(v: &RawValue) -> String { match v.kind { STRING => text_of(v), INTEGER => take_integer(v).to_string(), NUMBER => take_number(v).to_string(), _ => wrong("a text", v.kind) } }
}
impl Take for Entity { fn take(v: &RawValue) -> Entity { if v.kind == NIL { Entity::NONE } else { Entity(take_integer(v) as u32) } } }
impl Take for Object { fn take(v: &RawValue) -> Object { take_object(v) } }
impl Take for Function { fn take(v: &RawValue) -> Function { Function { callable: None, object: take_object(v) } } }
impl Take for Value { fn take(v: &RawValue) -> Value { take_value(v, 0) } }
impl<T: Take> Take for Option<T> { fn take(v: &RawValue) -> Option<T> { if v.kind == NIL { None } else { Some(T::take(v)) } } }
impl<T: Take> Take for Vec<T> {
    fn take(v: &RawValue) -> Vec<T> {
        let mut by_index = BTreeMap::new();
        each_in(v, |key, item| { if key.kind == INTEGER { by_index.insert(take_integer(key), T::take(item)); } });
        by_index.into_values().collect()
    }
}
impl<T: Take> Take for BTreeMap<String, T> { fn take(v: &RawValue) -> Self { let mut map = BTreeMap::new(); each_field(v, |k, item| { map.insert(k.to_string(), T::take(item)); }); map } }
macro_rules! take_numbers { ($($t:ty)*, $f:ident) => { $(impl Take for $t { fn take(v: &RawValue) -> $t { $f(v) as $t } })* }; }
take_numbers!(i8 i16 i32 i64 isize u8 u16 u32 usize, take_integer);
take_numbers!(f32 f64, take_number);
macro_rules! take_parts { ($($t:ident $($p:ident)+;)*) => { $(impl Take for $t {
    fn take(v: &RawValue) -> $t { let mut to = $t::default(); each_field(v, |name, item| match name { $(stringify!($p) => to.$p = Take::take(item),)+ _ => {} }); to }
})* }; }
take_parts! { Vector2 x y; Vector3 x y z; Vector4 x y z w; Quaternion x y z w; Color r g b a; Ray position direction; }

/// What a function gives: nothing, a value, or several as a tuple
pub trait Results { fn from(values: &[RawValue]) -> Self; }
pub struct One<T>(pub T);
impl<T: Take> Results for One<T> { fn from(v: &[RawValue]) -> Self { One(T::take(argument(v, 0))) } }
impl<A: Take, B: Take> Results for (A, B) { fn from(v: &[RawValue]) -> Self { (A::take(argument(v, 0)), B::take(argument(v, 1))) } }
impl<A: Take, B: Take, C: Take> Results for (A, B, C) { fn from(v: &[RawValue]) -> Self { (A::take(argument(v, 0)), B::take(argument(v, 1)), C::take(argument(v, 2))) } }
impl<A: Take, B: Take, C: Take, D: Take> Results for (A, B, C, D) {
    fn from(v: &[RawValue]) -> Self { (A::take(argument(v, 0)), B::take(argument(v, 1)), C::take(argument(v, 2)), D::take(argument(v, 3))) }
}

// ---------- Functions and objects of the engine ----------

pub fn text_key(name: &str) -> RawValue { RawValue { kind: STRING, as_: As { string: name.as_ptr().cast() }, length: name.len() } }
pub fn integer_key(i: i64) -> RawValue { RawValue { kind: INTEGER, as_: As { integer: i }, length: 0 } }

#[track_caller]
fn call_kept<R: Results>(function: c_int, row: &mut Row, live: bool) -> R {
    let (host, vm) = engine();
    while matches!(row.values.last(), Some(v) if v.kind == NIL) { row.values.pop(); }
    let _mark = Marked::new();
    let (mut results, mut count) = ([NOTHING; 8], 0);
    if !unsafe { (host.call)(vm, function, row.values.as_ptr(), row.values.len() as c_int, live, results.as_mut_ptr(), 8, &mut count) } { refused(); }
    R::from(&results[..(count.max(0) as usize).min(8)])
}

#[track_caller]
fn kept_global(name: &str) -> c_int {
    let (host, vm) = engine();
    let mut v = NOTHING;
    if !unsafe { (host.global)(vm, c_text(name).as_ptr(), &mut v) } { refused(); }
    if !matches!(v.kind, TABLE | OBJECT | FUNCTION) { panic!("the engine has no {name}"); }
    unsafe { (host.keep)(vm, v.as_.slot) }
}
#[track_caller]
fn keep_function(table: c_int, name: &str, whose: &str) -> c_int {
    let (host, vm) = engine();
    let mut v = NOTHING;
    if !unsafe { (host.get)(vm, table, &text_key(name), &mut v) } { refused(); }
    if v.kind != FUNCTION { panic!("{whose} has no function {name}: build the scripts again"); }
    let kept = unsafe { (host.keep)(vm, v.as_.slot) };
    g().functions.borrow_mut().push(kept);
    kept
}

/// A function of the engine's, looked up when it is first called. live: what it gives is an object of the engine's.
pub struct EngineFunction { module: &'static str, name: &'static str, live: bool, kept: Cell<c_int>, from: Cell<u32> }
unsafe impl Sync for EngineFunction {}                       // (engine() is asked first)
impl EngineFunction {
    pub const fn new(module: &'static str, name: &'static str, live: bool) -> Self { EngineFunction { module, name, live, kept: Cell::new(0), from: Cell::new(0) } }
    #[track_caller]
    pub fn call<R: Results>(&self, arguments: &[&dyn Give]) -> R {
        let (host, vm) = engine();
        let of_world = self.module == "world";
        if of_world && g().world.get() == 0 { let _mark = Marked::new(); g().world.set(kept_global("world")); }
        if self.from.get() != generation() {
            let _mark = Marked::new();
            let table = if of_world { g().world.get() } else { kept_global(self.module) };
            self.kept.set(keep_function(table, self.name, self.module));
            self.from.set(generation());
            if !of_world { unsafe { (host.drop)(vm, table) } }
        }
        let mut row = Row::default();
        if of_world { row.add(OBJECT, As { slot: g().world.get() }, 0); }
        for a in arguments { a.put(&mut row); }
        call_kept(self.kept.get(), &mut row, self.live)
    }
    #[track_caller]
    pub fn call_on<R: Results>(&self, object: &Object, arguments: &[&dyn Give]) -> R {
        engine();
        if object.is_none() { panic!("{}: there is no object", self.name); }
        if self.from.get() != generation() {
            let _mark = Marked::new();
            self.kept.set(keep_function(object_of(object), self.name, "the object"));
            self.from.set(generation());
        }
        let mut row = Row::default();
        object.put(&mut row);
        for a in arguments { a.put(&mut row); }
        call_kept(self.kept.get(), &mut row, self.live)
    }
}

/// Values that are arguments one by one, after the others
pub struct Spread(pub Vec<Value>);
impl Give for Spread { fn put(&self, r: &mut Row) { for v in &self.0 { v.put(r); } } }

#[track_caller]
pub fn constant(c: Constant) -> i64 {
    if let Some(v) = g().constants.borrow().get(&(c.module, c.name)) { return *v; }
    let (host, vm) = engine();
    let _mark = Marked::new();
    let mut v = NOTHING;
    let table = kept_global(c.module);
    let ok = unsafe { (host.get)(vm, table, &text_key(c.name), &mut v) };
    unsafe { (host.drop)(vm, table) };
    if !ok { refused(); }
    let v = take_integer(&v);
    g().constants.borrow_mut().insert((c.module, c.name), v);
    v
}

#[track_caller]
pub fn get_field<T: Take>(o: &Object, key: &RawValue) -> T {
    let (host, vm) = engine();
    let _mark = Marked::new();
    let mut v = NOTHING;
    if !unsafe { (host.get)(vm, object_of(o), key, &mut v) } { refused(); }
    T::take(&v)
}
#[track_caller]
pub fn get(o: &Object, key: &RawValue) -> Value { get_field(o, key) }
#[track_caller]
pub fn set(o: &Object, key: &RawValue, value: &dyn Give) {
    let (host, vm) = engine();
    let mut row = Row::default();
    value.put(&mut row);
    if !unsafe { (host.set)(vm, object_of(o), key, row.values.as_ptr(), row.values.len() as c_int) } { refused(); }
}
pub fn length(o: &Object) -> usize { let (host, vm) = engine(); let _mark = Marked::new(); unsafe { (host.length)(vm, (host.slot_of)(vm, object_of(o))).max(0) as usize } }
pub fn same_object(a: &Object, b: &Object) -> bool {
    match (&a.kept, &b.kept) {
        (None, None) => true,
        (Some(x), Some(y)) if Rc::ptr_eq(x, y) => true,
        (Some(_), Some(_)) => {
            let (host, vm) = engine();
            let _mark = Marked::new();
            unsafe { (host.identity)(vm, (host.slot_of)(vm, object_of(a))) == (host.identity)(vm, (host.slot_of)(vm, object_of(b))) }
        }
        _ => false,
    }
}
#[track_caller]
pub fn call_object(o: &Object, name: Option<&str>, arguments: &[Value]) -> Value {
    let (host, vm) = engine();
    let _mark = Marked::new();
    let mut row = Row::default();
    let mut found = None;
    if let Some(name) = name {
        let mut v = NOTHING;
        if !unsafe { (host.get)(vm, object_of(o), &text_key(name), &mut v) } { refused(); }
        if v.kind != FUNCTION { panic!("there is no function called {name}"); }
        if v.length & 2 != 0 { o.put(&mut row); }            // SCRIPT_METHOD: it wants its object first
        found = Some(Kept::of_slot(unsafe { v.as_.slot }));
    }
    for a in arguments { a.put(&mut row); }
    call_kept::<One<Value>>(found.as_ref().map_or_else(|| object_of(o), |k| k.object), &mut row, false).0
}
#[track_caller]
pub fn lua_globals() -> Object { let _mark = Marked::new(); Object { kept: Some(Rc::new(Kept { object: kept_global("_G"), from: generation() })) } }

/// A callback's result
pub fn give(result: &dyn Give) {
    let mut row = Row::default();
    result.put(&mut row);
    if row.values.len() == 1 && row.values[0].kind == NIL { return; }
    let (host, vm) = engine();
    if !unsafe { (host.give)(vm, row.values.as_ptr(), row.values.len() as c_int) } { refused(); }
}

// ---------- Components ----------

#[track_caller]
pub(crate) fn component_type(name: &str, size: usize) -> u32 {
    let (host, vm) = engine();
    let t = unsafe { (host.component_type)(vm, c_text(name).as_ptr(), size) };
    if t == 0 { refused(); }
    t
}
#[track_caller]
pub(crate) fn component(entity: Entity, kind: u32) -> *mut c_void { let (host, vm) = engine(); unsafe { (host.component)(vm, entity.0, kind) } }
#[track_caller]
pub(crate) fn add_component(entity: Entity, name: &str) { let (host, vm) = engine(); if !unsafe { (host.add_component)(vm, entity.0, c_text(name).as_ptr()) } { refused(); } }
#[track_caller]
pub(crate) fn entities(types: &[&str]) -> Vec<Entity> {
    let (host, vm) = engine();
    let names: Vec<CString> = types.iter().map(|t| c_text(t)).collect();
    let names: Vec<*const c_char> = names.iter().map(|t| t.as_ptr()).collect();
    let mut list = null_mut();
    let count = unsafe { (host.entities)(vm, names.as_ptr(), names.len() as c_int, &mut list) };
    if count < 0 { refused(); }
    if list.is_null() { return Vec::new(); }
    let found = unsafe { std::slice::from_raw_parts(list, count as usize) }.iter().map(|e| Entity(*e)).collect();
    unsafe { (host.free_entities)(list) };
    found
}

// ---------- Panics ----------

pub(crate) fn short_file(file: &str) -> String {
    let file = file.replace('\\', "/");
    let project = g().project.get();
    if !project.is_empty() && file.len() > project.len() && file.is_char_boundary(project.len()) && file[..project.len()].eq_ignore_ascii_case(project) && file.as_bytes()[project.len()] == b'/' {
        return file[project.len() + 1..].to_string();
    }
    file.find("/assets/").map_or(file.clone(), |at| file[at + 1..].to_string())
}
thread_local! { static LAST: RefCell<String> = const { RefCell::new(String::new()) }; }

fn message_of(payload: &(dyn Any + Send)) -> String {
    payload.downcast_ref::<&str>().map(|s| s.to_string()).or_else(|| payload.downcast_ref::<String>().cloned()).unwrap_or_else(|| "a panic".into())
}
fn placed(message: String, at: Option<&Location>) -> String {
    // One that a script further in was stopped by has its place
    if message.starts_with("assets/") { return message; }
    match at { Some(at) => { let file = short_file(at.file()); if file.starts_with("assets/") { format!("{file}:{}: {message}", at.line()) } else { message } } None => message }
}
fn watch_panics() {
    let before = std::panic::take_hook();
    std::panic::set_hook(Box::new(move |info| {
        if !GAME_THREAD.with(Cell::get) { return before(info); }
        let message = placed(message_of(info.payload()), info.location());
        LAST.with(|l| *l.borrow_mut() = message);
    }));
}
/// Runs f; a panic is its message
pub(crate) fn caught<R>(f: impl FnOnce() -> R) -> Result<R, String> {
    catch_unwind(AssertUnwindSafe(f)).map_err(|payload| {
        let message = LAST.with(|l| std::mem::take(&mut *l.borrow_mut()));
        // (dropping what was thrown may panic as well)
        let _ = catch_unwind(AssertUnwindSafe(move || drop(payload)));
        message
    })
}
/// The same for the engine: it is told
pub(crate) fn guarded<R>(failed: R, f: impl FnOnce() -> R) -> R {
    caught(f).unwrap_or_else(|message| {
        let g = g();
        if !g.vm.get().is_null() { unsafe { ((*g.host.get()).set_error)(g.vm.get(), c_text(&message).as_ptr()) } }
        failed
    })
}

// ---------- The module ----------

unsafe extern "C" fn attach(vm: *mut Vm, state: *mut c_void) {
    GAME_THREAD.with(|t| t.set(true));
    let g = g();
    g.vm.set(vm);
    g.state.set(state);
    g.world.set(0);
    g.generation.set(g.generation.get() + 1);
}
unsafe extern "C" fn detach(vm: *mut Vm) {
    let g = g();
    let host = &*g.host.get();
    for f in g.functions.take() { (host.drop)(vm, f); }
    if g.world.get() != 0 { (host.drop)(vm, g.world.replace(0)); }
    g.generation.set(g.generation.get() + 1);                // what else was kept is not to be dropped any more
    g.vm.set(null_mut());
    // The hook is code of this library, which goes now
    if !std::thread::panicking() { drop(std::panic::take_hook()); }
}
unsafe extern "C" fn hold(function: *const c_void) -> *mut c_void { Rc::increment_strong_count(function.cast::<Callable>()); function as *mut c_void }
unsafe extern "C" fn release(held: *mut c_void) { guarded((), || drop(Rc::from_raw(held.cast::<Callable>()))) }
unsafe extern "C" fn call_held(held: *mut c_void, args: *const RawValue, count: c_int) -> bool {
    guarded(false, || {
        Rc::increment_strong_count(held.cast::<Callable>()); // (it may let go of itself)
        let callable = Rc::from_raw(held.cast::<Callable>());
        let mut run = callable.run.try_borrow_mut().unwrap_or_else(|_| panic!("a function was called while it was still running"));
        (*run)(raw_arguments(args, count));
        true
    })
}
pub(crate) unsafe fn raw_arguments<'a>(args: *const RawValue, count: c_int) -> &'a [RawValue] { if args.is_null() || count <= 0 { &[] } else { std::slice::from_raw_parts(args, count as usize) } }

static MODULE: Module = Module { version: NATIVE_VERSION, script_count: script::script_count, script: script::script_at, attach, detach, hold, release, call_held };

pub unsafe fn open(host: *const Host, project: &'static str) -> *const Module {
    let g = g();
    g.host.set(host);
    g.project.set(project);
    script::name_files();
    watch_panics();
    &MODULE
}

/// The arguments of a call that had to wait
pub(crate) struct Later { row: Row }
impl Later {
    pub fn new(values: &[Value]) -> Later { let mut row = Row::default(); for v in values { v.put(&mut row); } Later { row } }
    pub fn values(&self) -> &[RawValue] { &self.row.values }
}
