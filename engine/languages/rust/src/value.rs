//! Values of any kind, objects and functions of the engine
use crate::host::{self, Give, IntoArguments, Kept, Row, Take};
use crate::math::*;
use crate::script::Entity;
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::fmt;
use std::rc::Rc;

/// Something that lives in the engine: a table of a Lua script, an inventory, a function. Clones are the same one.
#[derive(Clone, Default)]
pub struct Object { pub(crate) kept: Option<Rc<Kept>> }

impl Object {
    pub fn is_none(&self) -> bool { self.kept.is_none() }
    #[track_caller]
    pub fn get(&self, name: &str) -> Value { host::get(self, &host::text_key(name)) }
    /// As in Lua: lists count from 1
    #[track_caller]
    pub fn at(&self, index: i64) -> Value { host::get(self, &host::integer_key(index)) }
    #[track_caller]
    pub fn set(&self, name: &str, value: impl Into<Value>) { host::set(self, &host::text_key(name), &value.into()) }
    #[track_caller]
    pub fn set_at(&self, index: i64, value: impl Into<Value>) { host::set(self, &host::integer_key(index), &value.into()) }
    /// Calls a function in it, with the object first (Lua's `object:name(...)`) if it is one of its class
    #[track_caller]
    pub fn call(&self, name: &str, arguments: impl IntoArguments) -> Value { host::call_object(self, Some(name), &arguments.into_arguments()) }
    /// Calls the object itself, when it is a function
    #[track_caller]
    pub fn call_it(&self, arguments: impl IntoArguments) -> Value { host::call_object(self, None, &arguments.into_arguments()) }
}
impl PartialEq for Object { fn eq(&self, o: &Object) -> bool { host::same_object(self, o) } }
impl fmt::Debug for Object { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { f.write_str(if self.is_none() { "nil" } else { "an object" }) } }

pub(crate) struct Callable { pub run: RefCell<Box<dyn FnMut(&[crate::ffi::RawValue])>> }

/// A function for the engine to call, or one of the engine's. A closure gets what it has parameters for:
/// `Events::on("door", |who: Entity, open: bool| { ... }, None)`
#[derive(Clone, Default)]
pub struct Function { pub(crate) callable: Option<Rc<Callable>>, pub(crate) object: Object }

impl Function {
    pub fn new<A>(f: impl IntoFunction<A>) -> Function { f.into_function() }
    pub fn is_none(&self) -> bool { self.callable.is_none() && self.object.is_none() }
}
impl PartialEq for Function {
    fn eq(&self, o: &Function) -> bool {
        match (&self.callable, &o.callable) { (Some(a), Some(b)) => Rc::ptr_eq(a, b), (None, None) => self.object == o.object, _ => false }
    }
}
impl fmt::Debug for Function { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { f.write_str("a function") } }

/// A closure with up to eight parameters, or a [`Function`]
pub trait IntoFunction<A> { fn into_function(self) -> Function; }
impl IntoFunction<Function> for Function { fn into_function(self) -> Function { self } }
macro_rules! closures {
    ($($t:ident $i:tt),*) => {
        impl<F: FnMut($($t),*) -> R + 'static, R: Give, $($t: Take),*> IntoFunction<($($t,)*)> for F {
            #[allow(unused_variables)]
            fn into_function(mut self) -> Function {
                let run = move |args: &[crate::ffi::RawValue]| { let result = self($($t::take(host::argument(args, $i))),*); host::give(&result); };
                Function { callable: Some(Rc::new(Callable { run: RefCell::new(Box::new(run)) })), object: Object::default() }
            }
        }
    };
}
closures!();
closures!(A 0);
closures!(A 0, B 1);
closures!(A 0, B 1, C 2);
closures!(A 0, B 1, C 2, D 3);
closures!(A 0, B 1, C 2, D 3, E 4);
closures!(A 0, B 1, C 2, D 3, E 4, G 5);
closures!(A 0, B 1, C 2, D 3, E 4, G 5, H 6);
closures!(A 0, B 1, C 2, D 3, E 4, G 5, H 6, I 7);

/// A number with a name in the engine, such as `Key::W`
#[derive(Clone, Copy)]
pub struct Constant { pub(crate) module: &'static str, pub(crate) name: &'static str }
impl Constant { #[track_caller] pub fn value(self) -> i64 { host::constant(self) } }
impl From<Constant> for i64 { #[track_caller] fn from(c: Constant) -> i64 { c.value() } }
impl PartialEq<i64> for Constant { fn eq(&self, o: &i64) -> bool { self.value() == *o } }
impl PartialEq<Constant> for i64 { fn eq(&self, o: &Constant) -> bool { *self == o.value() } }
impl PartialEq for Constant { fn eq(&self, o: &Constant) -> bool { self.value() == o.value() } }
impl fmt::Debug for Constant { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{}::{}", self.module, self.name) } }

/// nil, a boolean, a number, a text, a table, an object or a function
#[derive(Clone, Debug, Default, PartialEq)]
pub enum Value {
    #[default]
    Nil,
    Bool(bool),
    Integer(i64),
    Number(f64),
    Text(String),
    Table(Table),
    Object(Object),
    Function(Function),
}
/// Nothing
pub const NIL: Value = Value::Nil;

/// A copy of a table: its list, and what has names
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Table { pub list: Vec<Value>, pub fields: BTreeMap<String, Value>, pub others: BTreeMap<i64, Value> }

impl Value {
    pub fn list<T: Into<Value>>(values: impl IntoIterator<Item = T>) -> Value {
        Value::Table(Table { list: values.into_iter().map(Into::into).collect(), ..Default::default() })
    }
    /// See the macro `table!`
    pub fn table(fields: impl IntoIterator<Item = (String, Value)>) -> Value {
        Value::Table(Table { fields: fields.into_iter().collect(), ..Default::default() })
    }
    pub fn is_nil(&self) -> bool { matches!(self, Value::Nil) }
    /// As in Lua: only nil and false are not
    pub fn is_true(&self) -> bool { !matches!(self, Value::Nil | Value::Bool(false)) }
    /// The value as a T, `None` if it is something else: `to::<i64>()`, `to::<Vector3>()`, `to::<Vec<String>>()`
    pub fn to<T: FromValue>(&self) -> Option<T> { T::from_value(self) }
    /// Of a table or an object, by name. What is not there is nil.
    #[track_caller]
    pub fn get(&self, name: &str) -> Value {
        match self { Value::Table(t) => t.fields.get(name).cloned().unwrap_or_default(), Value::Object(o) => o.get(name), _ => Value::Nil }
    }
    /// Of a list, from 0. What is not there is nil.
    #[track_caller]
    pub fn at(&self, index: usize) -> Value {
        match self { Value::Table(t) => t.list.get(index).cloned().unwrap_or_default(), Value::Object(o) => o.at(index as i64 + 1), _ => Value::Nil }
    }
    /// How many elements a list has
    pub fn len(&self) -> usize { match self { Value::Table(t) => t.list.len(), Value::Object(o) => host::length(o), _ => 0 } }
    pub fn is_empty(&self) -> bool { self.len() == 0 }
}
impl fmt::Display for Value {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        match self {
            Value::Nil => f.write_str("nil"),
            Value::Bool(v) => write!(f, "{v}"),
            Value::Integer(v) => write!(f, "{v}"),
            Value::Number(v) => write!(f, "{v}"),
            Value::Text(v) => f.write_str(v),
            Value::Object(v) => write!(f, "{v:?}"),
            Value::Function(v) => write!(f, "{v:?}"),
            Value::Table(t) => {
                f.write_str("{")?;
                let mut first = true;
                for v in &t.list { write!(f, "{}{v}", if first { "" } else { ", " })?; first = false; }
                for (k, v) in &t.fields { write!(f, "{}{k} = {v}", if first { "" } else { ", " })?; first = false; }
                f.write_str("}")
            }
        }
    }
}

macro_rules! from_for_value { ($($t:ty, $v:ident => $e:expr;)*) => { $(impl From<$t> for Value { fn from($v: $t) -> Value { $e } })* }; }
from_for_value! {
    bool, v => Value::Bool(v);
    i8, v => Value::Integer(v as i64); i16, v => Value::Integer(v as i64); i32, v => Value::Integer(v as i64); i64, v => Value::Integer(v); isize, v => Value::Integer(v as i64);
    u8, v => Value::Integer(v as i64); u16, v => Value::Integer(v as i64); u32, v => Value::Integer(v as i64); usize, v => Value::Integer(v as i64);
    f32, v => Value::Number(v as f64); f64, v => Value::Number(v);
    &str, v => Value::Text(v.into()); String, v => Value::Text(v); &String, v => Value::Text(v.clone());
    Entity, v => if v.is_some() { Value::Integer(v.0 as i64) } else { Value::Nil };
    Constant, v => Value::Integer(v.value());
    Object, v => if v.is_none() { Value::Nil } else { Value::Object(v) };
    Function, v => if v.is_none() { Value::Nil } else { Value::Function(v) };
    &Value, v => v.clone();
    Vector2, v => table! { "x" => v.x, "y" => v.y };
    Vector3, v => table! { "x" => v.x, "y" => v.y, "z" => v.z };
    Vector4, v => table! { "x" => v.x, "y" => v.y, "z" => v.z, "w" => v.w };
    Quaternion, v => table! { "x" => v.x, "y" => v.y, "z" => v.z, "w" => v.w };
    Color, v => table! { "r" => v.r, "g" => v.g, "b" => v.b, "a" => v.a };
}
impl<T: Into<Value>> From<Vec<T>> for Value { fn from(v: Vec<T>) -> Value { Value::list(v) } }
impl<T: Into<Value>, const N: usize> From<[T; N]> for Value { fn from(v: [T; N]) -> Value { Value::list(v) } }
impl<T: Into<Value>> From<Option<T>> for Value { fn from(v: Option<T>) -> Value { v.map_or(Value::Nil, Into::into) } }
use crate::table;

/// What a [`Value`] can be turned into
pub trait FromValue: Sized { fn from_value(value: &Value) -> Option<Self>; }
impl FromValue for Value { fn from_value(v: &Value) -> Option<Value> { Some(v.clone()) } }
impl FromValue for bool { fn from_value(v: &Value) -> Option<bool> { if let Value::Bool(b) = v { Some(*b) } else { None } } }
impl FromValue for String { fn from_value(v: &Value) -> Option<String> { if let Value::Text(s) = v { Some(s.clone()) } else { None } } }
impl FromValue for Object { fn from_value(v: &Value) -> Option<Object> { if let Value::Object(o) = v { Some(o.clone()) } else { None } } }
impl FromValue for Function { fn from_value(v: &Value) -> Option<Function> { if let Value::Function(o) = v { Some(o.clone()) } else { None } } }
impl FromValue for Entity { fn from_value(v: &Value) -> Option<Entity> { v.to::<u32>().map(Entity) } }
macro_rules! numbers {
    ($($t:ty)*) => { $(impl FromValue for $t { fn from_value(v: &Value) -> Option<$t> { match v { Value::Integer(i) => Some(*i as $t), Value::Number(n) => Some(*n as $t), _ => None } } })* };
}
numbers!(i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64);
macro_rules! parts {
    ($($t:ident $($p:ident)+;)*) => { $(impl FromValue for $t {
        fn from_value(v: &Value) -> Option<$t> { if matches!(v, Value::Table(_) | Value::Object(_)) { Some($t { $($p: v.get(stringify!($p)).to()?),+ }) } else { None } }
    })* };
}
parts! { Vector2 x y; Vector3 x y z; Vector4 x y z w; Quaternion x y z w; Color r g b a; }
impl<T: FromValue> FromValue for Vec<T> {
    fn from_value(v: &Value) -> Option<Vec<T>> { if matches!(v, Value::Table(_) | Value::Object(_)) { (0..v.len()).map(|i| v.at(i).to()).collect() } else { None } }
}
impl<T: FromValue> FromValue for BTreeMap<String, T> {
    fn from_value(v: &Value) -> Option<Self> { if let Value::Table(t) = v { t.fields.iter().map(|(k, v)| Some((k.clone(), v.to()?))).collect() } else { None } }
}
impl<T: FromValue> FromValue for Option<T> { fn from_value(v: &Value) -> Option<Option<T>> { if v.is_nil() { Some(None) } else { v.to().map(Some) } } }

impl Give for Value {
    fn put(&self, r: &mut Row) {
        match self {
            Value::Nil => r.nil(),
            Value::Bool(v) => v.put(r),
            Value::Integer(v) => r.integer(*v),
            Value::Number(v) => r.number(*v),
            Value::Text(v) => r.text(v),
            Value::Object(v) => v.put(r),
            Value::Function(v) => v.put(r),
            Value::Table(t) => {
                r.start();
                for (i, v) in t.list.iter().enumerate() { r.integer(i as i64 + 1); v.put(r); }
                for (k, v) in &t.others { r.integer(*k); v.put(r); }
                for (k, v) in &t.fields { r.text(k); v.put(r); }
                r.end();
            }
        }
    }
}
