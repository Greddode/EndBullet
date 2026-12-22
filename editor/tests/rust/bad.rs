use endbullet::prelude::*;

struct Bad;

impl EntityScript for Bad {
    fn new(_: Entity) -> Self { Bad }
    fn update(&mut self, _dt: f32) {
        panic!("on purpose");
    }
    fn reload(&mut self) { Lua.set("reloads", Lua.get("reloads").to::<i64>().unwrap_or(0) + 1); }
}
entity_script!(Bad);
