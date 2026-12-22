use endbullet::prelude::*;

struct Counter { entity: Entity, count: i32, name: String, list: Vec<f32>, home: Option<Vector3>, lost: i32 }

impl EntityScript for Counter {
    keep!(count, name, list, home);
    fn new(entity: Entity) -> Self { Counter { entity, count: 0, name: "none".into(), list: Vec::new(), home: None, lost: 0 } }
    fn start(&mut self) {
        Lua.set("starts", Lua.get("starts").to::<i64>().unwrap_or(0) + 1);
        self.count = 100;
        Events::on("ping", || Lua.set("pinged", Lua.get("pinged").to::<i64>().unwrap_or(0) + VERSION), None);
    }
    fn update(&mut self, _dt: f32) {
        self.count += 1;
        self.lost += 1;
        self.name = "set".into();
        self.list.push(1.5);
        self.home = Some(vector3(4.0, 0.0, 0.0));
        Lua.set("count", self.count);
        Lua.set("seen", Value::list([Value::from(VERSION), self.name.as_str().into(), self.list.len().into(), self.home.unwrap().x.into(), self.lost.into()]));
        if Lua.get("leave").is_true() { world.destroy(self.entity); Lua.set("left", self.count); }
    }
    fn on_trigger_enter(&mut self, other: Entity) { Lua.set("other", other); }
    fn stop(&mut self) { Lua.set("stopped", self.count); }
}
entity_script!(Counter);
