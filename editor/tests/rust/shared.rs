use endbullet::prelude::*;

#[track_caller]
pub fn check(ok: bool, what: &str) { if !ok { panic!("wrong: {what}"); } }

pub fn fails(f: impl FnOnce(), text: &str) {
    match attempt(f) { Ok(()) => panic!("did not fail: {text}"), Err(e) => if !e.contains(text) { panic!("failed with {e}, not {text}") } }
}
