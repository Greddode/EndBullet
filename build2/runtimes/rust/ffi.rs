//! engine/languages/eb_native.h in Rust: the two have to be the same
use std::ffi::{c_char, c_int, c_void};

pub const NATIVE_VERSION: c_int = 1;

pub const NIL: c_int = 0;
pub const BOOL: c_int = 1;
pub const INTEGER: c_int = 2;
pub const NUMBER: c_int = 3;
pub const STRING: c_int = 4;
pub const ENTITY: c_int = 5;
pub const TABLE: c_int = 6;
pub const END: c_int = 7;
pub const OBJECT: c_int = 8;
pub const FUNCTION: c_int = 9;
pub const CALLBACK: c_int = 10;

#[repr(C)]
pub struct Vm { _private: [u8; 0] }

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Callback { pub function: *const c_void, pub state: *mut c_void }

#[repr(C)]
#[derive(Clone, Copy)]
pub union As {
    pub boolean: bool,
    pub integer: i64,
    pub number: f64,
    pub string: *const c_char,
    pub entity: u32,
    pub slot: c_int,                                         // or object
    pub callback: Callback,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RawValue { pub kind: c_int, pub as_: As, pub length: usize }

pub const NOTHING: RawValue = RawValue { kind: NIL, as_: As { callback: Callback { function: std::ptr::null(), state: std::ptr::null_mut() } }, length: 0 };

#[repr(C)]
pub struct Host {
    pub version: c_int,
    pub report_error: unsafe extern "C" fn(*mut Vm, *const c_char),
    pub log: unsafe extern "C" fn(c_int, *const c_char),
    pub read_file: unsafe extern "C" fn(*mut Vm, *const c_char) -> *mut c_char,
    pub free_text: unsafe extern "C" fn(*mut c_char),
    pub error: unsafe extern "C" fn(*mut Vm) -> *const c_char,
    pub set_error: unsafe extern "C" fn(*mut Vm, *const c_char),
    pub mark: unsafe extern "C" fn(*mut Vm) -> c_int,
    pub reset: unsafe extern "C" fn(*mut Vm, c_int),
    pub global: unsafe extern "C" fn(*mut Vm, *const c_char, *mut RawValue) -> bool,
    pub keep: unsafe extern "C" fn(*mut Vm, c_int) -> c_int,
    pub drop: unsafe extern "C" fn(*mut Vm, c_int),
    pub slot_of: unsafe extern "C" fn(*mut Vm, c_int) -> c_int,
    pub identity: unsafe extern "C" fn(*mut Vm, c_int) -> *const c_void,
    pub call: unsafe extern "C" fn(*mut Vm, c_int, *const RawValue, c_int, bool, *mut RawValue, c_int, *mut c_int) -> bool,
    pub get: unsafe extern "C" fn(*mut Vm, c_int, *const RawValue, *mut RawValue) -> bool,
    pub set: unsafe extern "C" fn(*mut Vm, c_int, *const RawValue, *const RawValue, c_int) -> bool,
    pub list_length: unsafe extern "C" fn(*mut Vm, c_int) -> c_int,
    pub length: unsafe extern "C" fn(*mut Vm, c_int) -> c_int,
    pub next: unsafe extern "C" fn(*mut Vm, c_int, bool, *mut c_int, *mut RawValue, *mut RawValue) -> bool,
    pub give: unsafe extern "C" fn(*mut Vm, *const RawValue, c_int) -> bool,
    pub add_component: unsafe extern "C" fn(*mut Vm, u32, *const c_char) -> bool,
    pub views: [*mut c_void; 6],
    pub entities: unsafe extern "C" fn(*mut Vm, *const *const c_char, c_int, *mut *mut u32) -> c_int,
    pub free_entities: unsafe extern "C" fn(*mut u32),
    pub component_type: unsafe extern "C" fn(*mut Vm, *const c_char, usize) -> u32,
    pub component: unsafe extern "C" fn(*mut Vm, u32, u32) -> *mut c_void,
}

pub const CALL_OK: c_int = 0;
pub const CALL_MISSING: c_int = 1;
pub const CALL_FAILED: c_int = 2;

#[repr(C)]
pub struct RawState {
    pub context: *mut c_void,
    pub save: unsafe extern "C" fn(*mut c_void, *const c_char, *const c_void, usize),
    pub load: unsafe extern "C" fn(*mut c_void, *const c_char, *mut usize) -> *const c_void,
}

#[repr(C)]
pub struct RawScript {
    pub file: *const c_char,
    pub create: unsafe extern "C" fn(u32) -> *mut c_void,
    pub destroy: unsafe extern "C" fn(*mut c_void),
    pub call: unsafe extern "C" fn(*mut c_void, *const c_char, *const RawValue, c_int) -> c_int,
    pub state: unsafe extern "C" fn(*mut c_void, *const RawState, bool) -> bool,
}

#[repr(C)]
pub struct Module {
    pub version: c_int,
    pub script_count: unsafe extern "C" fn() -> c_int,
    pub script: unsafe extern "C" fn(c_int) -> *const RawScript,
    pub attach: unsafe extern "C" fn(*mut Vm, *mut c_void),
    pub detach: unsafe extern "C" fn(*mut Vm),
    pub hold: unsafe extern "C" fn(*const c_void) -> *mut c_void,
    pub release: unsafe extern "C" fn(*mut c_void),
    pub call_held: unsafe extern "C" fn(*mut c_void, *const RawValue, c_int) -> bool,
}
