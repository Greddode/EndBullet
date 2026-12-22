//! EndBullet for Rust: the engine, under the names the other script languages use.
//!
//! ```ignore
//! use endbullet::prelude::*;
//!
//! struct Spin { entity: Entity, speed: f32 }
//!
//! impl EntityScript for Spin {
//!     keep!(speed);                      // still there when the code is built again while the game runs
//!
//!     fn new(entity: Entity) -> Self { Spin { entity, speed: 2.0 } }
//!
//!     fn update(&mut self, dt: f32) {
//!         if let Some(mut t) = world.get::<Transform>(self.entity) { t.position.y += self.speed * dt; }
//!     }
//! }
//! entity_script!(Spin);
//! ```
//!
//! One script for each .rs file. What the engine refuses is a panic; a script that panics stops until the code is
//! built again, and [`attempt`] gives a `Result` instead.
#![allow(non_snake_case, non_camel_case_types, non_upper_case_globals, clippy::all)]

mod host;
mod math;
mod script;
mod value;
#[doc(hidden)]
pub mod ffi;

pub mod api {
    //! Every function of the engine. Generated from the engine's script API.
    #![allow(unused_imports, unused_mut)]
    use crate::host::*;
    use crate::{components::*, math::*, script::*, value::*};
    include!("endbullet_api.rs");
}

pub mod components {
    //! Every component of the game. Written by the editor before each build.
    #![allow(unused_imports)]
    use crate::{math::*, script::*};
    include!("endbullet_components.rs");
}

pub use math::{Color, Quaternion, Ray, Vector2, Vector3, Vector4};
pub use script::{attempt, with_script, Comp, Component, Entity, Keep, Text};
pub use value::{Constant, FromValue, Function, Object, Value, NIL};

/// What a script starts with: `use endbullet::prelude::*;`
pub mod prelude {
    pub use crate::api::*;
    pub use crate::components::*;
    pub use crate::math::*;
    pub use crate::script::{attempt, with_script, world, Comp, Component, Entity, Lua, State, Text};
    pub use crate::value::{Constant, FromValue, Function, Object, Value, NIL};
    pub use crate::{entity_script, keep, log, log_error, log_warning, table};
}

#[doc(hidden)]
pub mod inside {
    pub use crate::host::{log, open, IntoArguments};
    pub use crate::script::{register, script_of, Registered};
    pub use crate::ffi::{Host, Module};
}

/// Writes to the engine's log, as `format!` would write it
#[macro_export]
macro_rules! log { ($($t:tt)*) => { $crate::inside::log(0, &::std::format!($($t)*)) }; }
/// A warning in the engine's log
#[macro_export]
macro_rules! log_warning { ($($t:tt)*) => { $crate::inside::log(1, &::std::format!($($t)*)) }; }
/// An error in the engine's log
#[macro_export]
macro_rules! log_error { ($($t:tt)*) => { $crate::inside::log(2, &::std::format!($($t)*)) }; }

/// A table of names and values of any kind: `table! { "hp" => 5, "name" => "Ann" }`
#[macro_export]
macro_rules! table {
    ($($name:expr => $value:expr),* $(,)?) => { $crate::Value::table([$(($name.to_string(), $crate::Value::from($value))),*]) };
}

/// In an `impl EntityScript`: the fields that keep their values when the code is built again while the game runs
#[macro_export]
macro_rules! keep {
    ($($field:ident),* $(,)?) => { fn keep_state(&mut self, state: &mut $crate::prelude::State) { $(state.keep(::std::stringify!($field), &mut self.$field);)* } };
}

/// Makes a type the script of its file
#[macro_export]
macro_rules! entity_script {
    ($script:ty) => {
        const _: () = {
            extern "C" fn add() {
                static mut THIS: $crate::inside::Registered = $crate::inside::script_of::<$script>();
                unsafe { $crate::inside::register(::std::ptr::addr_of_mut!(THIS), ::std::file!()) }
            }
            // Runs when the library is loaded
            #[used]
            #[cfg_attr(windows, link_section = ".CRT$XCU")]
            #[cfg_attr(target_os = "macos", link_section = "__DATA,__mod_init_func")]
            #[cfg_attr(not(any(windows, target_os = "macos")), link_section = ".init_array")]
            static ADD: extern "C" fn() = add;
        };
    };
}

/// What the engine opens. The editor writes the one line that calls this.
#[doc(hidden)]
#[macro_export]
macro_rules! module {
    ($project:expr) => {
        #[no_mangle]
        pub unsafe extern "C" fn EbNative_Open(host: *const $crate::inside::Host) -> *const $crate::inside::Module { $crate::inside::open(host, $project) }
    };
}
