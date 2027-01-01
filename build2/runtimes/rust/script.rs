//! Entities, components, and entity scripts
use crate::api::EntityScript;
use crate::ffi::{RawScript, RawState, RawValue, CALL_FAILED, CALL_MISSING, CALL_OK};
use crate::host::{self, caught, guarded, raw_arguments, IntoArguments};
use crate::math::*;
use crate::value::Value;
use std::any::Any;
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fmt;
use std::marker::PhantomData;
use std::ops::{Deref, DerefMut};
use std::ptr::{null, null_mut};
use std::rc::Rc;

/// Something in the world. `Entity::NONE` is no entity: `parent.some()` makes an `Option` of one that may be it.
#[repr(transparent)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct Entity(pub u32);
impl Entity {
    pub const NONE: Entity = Entity(0);
    pub fn is_none(self) -> bool { self.0 == 0 }
    pub fn is_some(self) -> bool { self.0 != 0 }
    pub fn some(self) -> Option<Entity> { if self.is_some() { Some(self) } else { None } }
}
impl fmt::Display for Entity { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{}", self.0) } }

/// Text in a component: up to N - 1 bytes, the rest is cut off
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text<const N: usize>(pub [u8; N]);
impl<const N: usize> Text<N> {
    pub fn as_str(&self) -> &str {
        let n = self.0.iter().position(|b| *b == 0).unwrap_or(N);
        match std::str::from_utf8(&self.0[..n]) { Ok(s) => s, Err(e) => std::str::from_utf8(&self.0[..e.valid_up_to()]).unwrap_or("") }
    }
    pub fn set(&mut self, s: &str) {
        let mut n = s.len().min(N.saturating_sub(1));
        while !s.is_char_boundary(n) { n -= 1; }
        self.0 = [0; N];
        self.0[..n].copy_from_slice(&s.as_bytes()[..n]);
    }
}
impl<const N: usize> Default for Text<N> { fn default() -> Self { Text([0; N]) } }
impl<const N: usize> From<&str> for Text<N> { fn from(s: &str) -> Self { let mut t = Text::default(); t.set(s); t } }
impl<const N: usize> PartialEq<str> for Text<N> { fn eq(&self, s: &str) -> bool { self.as_str() == s } }
impl<const N: usize> PartialEq<&str> for Text<N> { fn eq(&self, s: &&str) -> bool { self.as_str() == *s } }
impl<const N: usize> fmt::Display for Text<N> { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { f.write_str(self.as_str()) } }
impl<const N: usize> fmt::Debug for Text<N> { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{:?}", self.as_str()) } }

// ---------- Components ----------

/// A component: the editor writes these.
/// # Safety
/// It has to be laid out as the engine's.
pub unsafe trait Component: Copy + 'static { const NAME: &'static str; }

/// The component of an entity, in the game's own memory: what is written to it is there at once. It is looked up
/// each time, as components move when others are added or removed; `let t = &mut *t;` does so once.
pub struct Comp<T: Component> { entity: Entity, kind: u32, of: PhantomData<*mut T> }
impl<T: Component> Comp<T> {
    pub fn entity(&self) -> Entity { self.entity }
    fn at(entity: Entity, kind: u32) -> Option<Self> { if host::component(entity, kind).is_null() { None } else { Some(Comp { entity, kind, of: PhantomData }) } }
    #[track_caller]
    fn find(&self) -> *mut T {
        let p = host::component(self.entity, self.kind).cast::<T>();
        if p.is_null() { panic!("the entity has no {} any more", T::NAME); }
        p
    }
}
impl<T: Component> Deref for Comp<T> { type Target = T; #[track_caller] fn deref(&self) -> &T { unsafe { &*self.find() } } }
impl<T: Component> DerefMut for Comp<T> { #[track_caller] fn deref_mut(&mut self) -> &mut T { unsafe { &mut *self.find() } } }
impl<T: Component + fmt::Debug> fmt::Debug for Comp<T> { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { (**self).fmt(f) } }

thread_local! { static KINDS: RefCell<HashMap<&'static str, (u32, u32)>> = RefCell::default(); }
#[track_caller]
fn kind_of<T: Component>() -> u32 {
    let now = host::generation();
    if let Some((kind, from)) = KINDS.with(|k| k.borrow().get(T::NAME).copied()) { if from == now { return kind; } }
    let kind = host::component_type(T::NAME, std::mem::size_of::<T>());
    KINDS.with(|k| k.borrow_mut().insert(T::NAME, (kind, now)));
    kind
}

/// A component, or several as a tuple, for `world.each`
pub trait Components { type Item; fn names() -> Vec<&'static str>; fn of(entity: Entity) -> Option<Self::Item>; }
impl<T: Component> Components for T {
    type Item = (Entity, Comp<T>);
    fn names() -> Vec<&'static str> { vec![T::NAME] }
    fn of(e: Entity) -> Option<Self::Item> { Some((e, Comp::at(e, kind_of::<T>())?)) }
}
macro_rules! components {
    ($($t:ident)+) => { impl<$($t: Component),+> Components for ($($t,)+) {
        type Item = (Entity, $(Comp<$t>),+);
        fn names() -> Vec<&'static str> { vec![$($t::NAME),+] }
        fn of(e: Entity) -> Option<Self::Item> { Some((e, $(Comp::at(e, kind_of::<$t>())?),+)) }
    } };
}
components!(A B);
components!(A B C);
components!(A B C D);
components!(A B C D E);
components!(A B C D E F);
components!(A B C D E F G);
components!(A B C D E F G H);

/// The game's world
#[derive(Clone, Copy)]
pub struct World;
pub const world: World = World;
impl World {
    /// An entity's component, `None` if it has none
    #[track_caller]
    pub fn get<T: Component>(self, entity: Entity) -> Option<Comp<T>> { Comp::at(entity, kind_of::<T>()) }
    #[track_caller]
    pub fn has<T: Component>(self, entity: Entity) -> bool { self.get::<T>(entity).is_some() }
    /// Adds one with its usual values, or gives the one there is
    #[track_caller]
    pub fn add<T: Component>(self, entity: Entity) -> Comp<T> {
        let kind = kind_of::<T>();
        host::add_component(entity, T::NAME);
        Comp { entity, kind, of: PhantomData }
    }
    /// Adds or replaces one: `world.set(e, Body { mass: 2.0, ..Default::default() })`
    #[track_caller]
    pub fn set<T: Component>(self, entity: Entity, value: T) -> Comp<T> { let mut c = self.add::<T>(entity); *c = value; c }
    #[track_caller]
    pub fn remove<T: Component>(self, entity: Entity) { self.remove_named(entity, T::NAME); }
    /// How many entities have it
    #[track_caller]
    pub fn count<T: Component>(self) -> i64 { self.count_named(T::NAME) }
    /// The entities that have all the components: `for (e, mut t, spin) in world.each::<(Transform, Spin)>()`. Those that
    /// lose one while the loop runs are left out.
    #[track_caller]
    pub fn each<T: Components>(self) -> impl Iterator<Item = T::Item> { host::entities(&T::names()).into_iter().filter_map(T::of) }
}

/// What Lua scripts define: `Lua.get("score")`, `Lua.set("score", 5)`, `Lua.call("give_reward", entity)`
#[derive(Clone, Copy)]
pub struct Lua;
impl Lua {
    #[track_caller]
    pub fn get(self, name: &str) -> Value { host::lua_globals().get(name) }
    #[track_caller]
    pub fn set(self, name: &str, value: impl Into<Value>) { host::lua_globals().set(name, value) }
    #[track_caller]
    pub fn call(self, name: &str, arguments: impl IntoArguments) -> Value { host::lua_globals().call(name, arguments) }
}

/// Runs f; when it panics, as it does when the engine refuses a call, gives the message
pub fn attempt<R>(f: impl FnOnce() -> R) -> Result<R, String> { caught(f) }

// ---------- What stays when the code is built again ----------

/// What `keep!` can keep: numbers, booleans, vectors, entities, text, and lists, arrays and options of these
pub trait Keep { fn save(&self, to: &mut Vec<u8>); fn load(from: &mut &[u8]) -> Option<Self> where Self: Sized; }
fn cut<'a>(from: &mut &'a [u8], n: usize) -> Option<&'a [u8]> { if from.len() < n { return None; } let (a, b) = from.split_at(n); *from = b; Some(a) }
macro_rules! keep_numbers { ($($t:ty)*) => { $(impl Keep for $t {
    fn save(&self, to: &mut Vec<u8>) { to.extend_from_slice(&self.to_ne_bytes()); }
    fn load(from: &mut &[u8]) -> Option<$t> { Some(<$t>::from_ne_bytes(cut(from, std::mem::size_of::<$t>())?.try_into().ok()?)) }
})* }; }
keep_numbers!(i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64);
macro_rules! keep_parts { ($($t:ident $($p:ident)+;)*) => { $(impl Keep for $t {
    fn save(&self, to: &mut Vec<u8>) { $(self.$p.save(to);)+ }
    fn load(from: &mut &[u8]) -> Option<$t> { Some($t { $($p: Keep::load(from)?),+ }) }
})* }; }
keep_parts! { Vector2 x y; Vector3 x y z; Vector4 x y z w; Quaternion x y z w; Color r g b a; }
impl Keep for Entity { fn save(&self, to: &mut Vec<u8>) { self.0.save(to) } fn load(from: &mut &[u8]) -> Option<Entity> { u32::load(from).map(Entity) } }
impl Keep for bool { fn save(&self, to: &mut Vec<u8>) { to.push(*self as u8) } fn load(from: &mut &[u8]) -> Option<bool> { Some(cut(from, 1)?[0] != 0) } }
impl Keep for String {
    fn save(&self, to: &mut Vec<u8>) { self.len().save(to); to.extend_from_slice(self.as_bytes()); }
    fn load(from: &mut &[u8]) -> Option<String> { let n = usize::load(from)?; String::from_utf8(cut(from, n)?.to_vec()).ok() }
}
impl<T: Keep> Keep for Vec<T> {
    fn save(&self, to: &mut Vec<u8>) { self.len().save(to); for v in self { v.save(to); } }
    fn load(from: &mut &[u8]) -> Option<Vec<T>> { let n = usize::load(from)?; (0..n).map(|_| T::load(from)).collect() }
}
impl<T: Keep, const N: usize> Keep for [T; N] {
    fn save(&self, to: &mut Vec<u8>) { for v in self { v.save(to); } }
    fn load(from: &mut &[u8]) -> Option<[T; N]> { (0..N).map(|_| T::load(from)).collect::<Option<Vec<T>>>()?.try_into().ok() }
}
impl<T: Keep> Keep for Option<T> {
    fn save(&self, to: &mut Vec<u8>) { self.is_some().save(to); if let Some(v) = self { v.save(to); } }
    fn load(from: &mut &[u8]) -> Option<Option<T>> { if bool::load(from)? { Some(Some(T::load(from)?)) } else { Some(None) } }
}

/// What a script keeps when its code is built again
pub struct State { raw: *const RawState, saving: bool }
impl State {
    /// `keep!` calls this for each field. One that has another type now is not restored.
    pub fn keep<T: Keep>(&mut self, name: &str, value: &mut T) {
        let Ok(tag) = CString::new(format!("{name}:{}", std::any::type_name::<T>())) else { return };
        let raw = unsafe { &*self.raw };
        if self.saving {
            let mut bytes = Vec::new();
            value.save(&mut bytes);
            unsafe { (raw.save)(raw.context, tag.as_ptr(), bytes.as_ptr().cast(), bytes.len()) }
        } else {
            let mut n = 0;
            let p = unsafe { (raw.load)(raw.context, tag.as_ptr(), &mut n) };
            if p.is_null() { return; }
            if let Some(v) = T::load(&mut unsafe { std::slice::from_raw_parts(p.cast::<u8>(), n) }) { *value = v; }
        }
    }
}

// ---------- Scripts ----------

/// A script's object. The engine may call it again while it runs (it destroys an entity, a trigger tells it so):
/// such calls wait until it is done.
struct Running<T> { script: RefCell<T>, later: RefCell<Vec<(String, Vec<Value>)>> }

thread_local! {
    static RUNNING: RefCell<HashMap<Entity, Rc<dyn Any>>> = RefCell::default();
    static MISSING: Cell<bool> = const { Cell::new(false) };
}
#[doc(hidden)]
pub fn missing() { MISSING.with(|m| m.set(true)); }      // a function the script does not have was called

/// Uses the script of an entity: `with_script(entity, |door: &mut Door| door.open())`. `None` if it has no such script, or
/// that script is running right now. This is also how a function that was given to the engine gets at its script.
pub fn with_script<T: EntityScript, R>(entity: Entity, f: impl FnOnce(&mut T) -> R) -> Option<R> {
    let it = RUNNING.with(|r| r.borrow().get(&entity).cloned())?.downcast::<Running<T>>().ok()?;
    let result = { let mut script = it.script.try_borrow_mut().ok()?; f(&mut script) };
    run_later(&it);
    Some(result)
}

fn hook<T: EntityScript>(it: &Running<T>, name: &str, args: &[RawValue]) -> Option<c_int> {
    let mut script = it.script.try_borrow_mut().ok()?;
    MISSING.with(|m| m.set(false));
    let known = crate::api::call_hook(&mut *script, name, args);
    Some(if known && !MISSING.with(|m| m.replace(false)) { CALL_OK } else { CALL_MISSING })
}
fn run_later<T: EntityScript>(it: &Running<T>) {
    loop {
        let next = { let mut later = it.later.borrow_mut(); if later.is_empty() { return } later.remove(0) };
        let row = host::Later::new(&next.1);
        if hook(it, &next.0, row.values()).is_none() { return; }
    }
}

unsafe extern "C" fn create<T: EntityScript>(entity: u32) -> *mut c_void {
    guarded(null_mut(), || {
        let entity = Entity(entity);
        let it = Rc::new(Running { script: RefCell::new(T::new(entity)), later: RefCell::default() });
        RUNNING.with(|r| r.borrow_mut().insert(entity, it.clone()));
        Box::into_raw(Box::new((entity, it))).cast()
    })
}
unsafe extern "C" fn destroy<T: EntityScript>(this: *mut c_void) {
    guarded((), || {
        let (entity, it) = *Box::from_raw(this.cast::<(Entity, Rc<Running<T>>)>());
        let gone = RUNNING.with(|r| {
            let mut r = r.borrow_mut();
            let same = r.get(&entity).is_some_and(|x| std::ptr::eq(Rc::as_ptr(x).cast::<()>(), Rc::as_ptr(&it).cast::<()>()));
            if same { r.remove(&entity) } else { None }
        });
        drop(gone);
        drop(it);
    })
}
unsafe extern "C" fn call<T: EntityScript>(this: *mut c_void, name: *const c_char, args: *const RawValue, count: c_int) -> c_int {
    guarded(CALL_FAILED, || {
        let it = (*this.cast::<(Entity, Rc<Running<T>>)>()).1.clone();       // (it may be destroyed meanwhile)
        let name = CStr::from_ptr(name).to_str().unwrap_or("");
        let args = raw_arguments(args, count);
        let Some(result) = hook(&it, name, args) else {
            it.later.borrow_mut().push((name.to_string(), args.iter().map(host::Take::take).collect()));
            return CALL_OK;
        };
        run_later(&it);
        result
    })
}
unsafe extern "C" fn state<T: EntityScript>(this: *mut c_void, state: *const RawState, saving: bool) -> bool {
    guarded(false, || {
        let it = (*this.cast::<(Entity, Rc<Running<T>>)>()).1.clone();
        it.script.borrow_mut().keep_state(&mut State { raw: state, saving });
        true
    })
}

#[doc(hidden)]
pub struct Registered { raw: RawScript, file: &'static str, next: *mut Registered }
#[doc(hidden)]
pub const fn script_of<T: EntityScript>() -> Registered {
    Registered { raw: RawScript { file: null(), create: create::<T>, destroy: destroy::<T>, call: call::<T>, state: state::<T> }, file: "", next: null_mut() }
}

struct First(Cell<*mut Registered>);
unsafe impl Sync for First {}                                // (only while the library is loaded, and then only read)
static FIRST: First = First(Cell::new(null_mut()));
/// # Safety
/// Once for each, while the library is loaded.
#[doc(hidden)]
pub unsafe fn register(this: *mut Registered, file: &'static str) {
    (*this).file = file;
    (*this).next = FIRST.0.replace(this);
}
fn scripts() -> impl Iterator<Item = *mut Registered> {
    let mut at = FIRST.0.get();
    std::iter::from_fn(move || { if at.is_null() { return None; } let now = at; at = unsafe { (*at).next }; Some(now) })
}
/// As the engine calls them: assets/scripts/spin.rs
pub(crate) fn name_files() {
    for s in scripts() { unsafe { if (*s).raw.file.is_null() { (*s).raw.file = CString::new(host::short_file((*s).file)).unwrap_or_default().into_raw(); } } }
}
pub(crate) unsafe extern "C" fn script_count() -> c_int { scripts().count() as c_int }
pub(crate) unsafe extern "C" fn script_at(i: c_int) -> *const RawScript { scripts().nth(i.max(0) as usize).map_or(null(), |s| std::ptr::addr_of!((*s).raw)) }
