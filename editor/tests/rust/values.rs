use crate::scripts::shared::*;
use endbullet::prelude::*;

struct Item { entity: Entity, total: f64 }

impl EntityScript for Item {
    fn new(entity: Entity) -> Self { Item { entity, total: 0.0 } }
    fn start(&mut self) {
        let entity = self.entity;
        // Values there and back
        check(Lua.call("echo", 5).to::<i32>() == Some(5), "integer");
        check(Lua.call("kind", 5) == "integer".into() && Lua.call("kind", 1.5) == "float".into() && Lua.call("kind", NIL) == "nil".into(), "kinds");
        check(Lua.call("echo", "hé").to::<String>().unwrap() == "hé", "text");
        check(Lua.call("echo", "a\0b").to::<String>().unwrap().len() == 3, "text with a zero");
        check(Lua.call("echo", "") == Value::Text(String::new()), "empty text");
        check(Lua.call("echo", vector3(1.0, 2.0, 3.0)).to::<Vector3>() == Some(vector3(1.0, 2.0, 3.0)), "vector");
        check(Lua.call("echo", (vec![4, 5, 6],)).to::<Vec<i64>>() == Some(vec![4, 5, 6]), "list");
        let t = table! { "a" => 1, "list" => Value::list([Value::from(1), "two".into(), true.into()]) };
        check(Lua.call("echo", &t) == t, "table");
        check(Lua.call("echo", &t).get("list").at(1) == "two".into() && t.get("nope").is_nil() && t.get("list").len() == 3, "parts of a table");
        check(t.get("a").to::<String>().is_none(), "another type");
        // What Lua has is live
        let shared = Lua.get("shared").to::<Object>().unwrap();
        shared.set("n", 7);
        check(Lua.get("shared").get("n") == 7.into(), "live");
        check(shared.call("twice", 4) == 8.into(), "call");
        check(shared == Lua.get("shared").to::<Object>().unwrap(), "same object");
        // The engine's functions
        fails(|| { world.position(Entity::NONE); }, "");
        let child = world.spawn("child", entity);
        check(world.parent(child) == Some(entity) && world.parent(entity).is_none(), "parent");
        world.set_position(child, vector3(1.0, 2.0, 3.0));
        check(world.position(child) == vector3(1.0, 2.0, 3.0), "position");
        check(world.children(entity) == [child], "children");
        check(Physics::raycast(vector3(0.0, 50.0, 0.0), Vector3::UP, 10, QueryOptions { triggers: Some(true), ..Default::default() }).is_none(), "no hit");
        check(Physics::raycast(vector3(0.0, 50.0, 0.0), Vector3::UP, None, None).is_none(), "no hit, nothing given");
        Random::seed(5);
        let a = Random::int(1, 1000000);
        Random::seed(5);
        check(a == Random::int(1, 1000000), "random");
        let dice = Random::new(3);
        check(dice.int(2, 2) == 2 && !dice.state().is_empty(), "stream");
        let (x, y, floor) = Grid::to_cell(Vector3::ZERO);
        check(x == 0 && y == 0 && floor == 0, "several results");
        let bag = Inventory::new(4, InventoryOptions { name: Some("bag".into()), ..Default::default() });
        check(bag.size() == 4 && bag.name() == "bag" && bag.get(1).is_none(), "class fields");
        bag.set_money(2.5);
        check(bag.money() == 2.5, "set field");
        check(Key::W == 87 && Lua.call("echo", (Key::W,)) == Key::W.into(), "constants");
        // Events, with functions of every kind
        Events::on("hit", move |who: Entity, much: f64| { check(who == entity, "who"); Lua.set("total", Lua.get("total").to::<f64>().unwrap_or(0.0) + much); }, None);
        Events::emit("hit", (entity, 2));
        Events::emit("hit", (entity, 3.5));
        check(Lua.get("total") == 5.5.into(), "events");
        let mut calls = 0;
        let handle = Events::on("off", move || { calls += 1; Lua.set("calls", calls); }, entity);
        Events::emit("off", ());
        Events::emit("off", ());
        Events::off(handle);
        Events::emit("off", ());
        check(Lua.get("calls") == 2.into(), "off");
        check(with_script(entity, |_: &mut Item| ()).is_none(), "it runs right now");
        Events::on("later", move |by: f64| { with_script(entity, |me: &mut Item| { me.total += by; Lua.set("later", me.total); }); }, None);
        check(Lua.call("apply", (Function::new(|x: i64| x * 3), 5)) == 15.into(), "a function's result");
        fails(|| { Lua.call("apply", (Function::new(|x: i64| -> i64 { if x > 0 { panic!("mine") } x }), 5)); }, "mine");
        fails(|| { Lua.call("nope", ()); }, "no function called nope");
        check(std::thread::spawn(|| std::panic::catch_unwind(|| world.position(Entity(1))).is_err()).join().unwrap(), "only on the game's thread");
        // Components
        let mut p = world.add::<Probe>(entity);
        check(p.speed == 5.0 && p.lives == 3 && p.tint == color(1, 2, 3, 255) && p.title == "hero" && p.marks[2] == 3.0, "values of a new one");
        check(Probe::default().title == "hero" && Probe::default().lives == 3, "default");
        p.title.set("much too long");
        check(p.title == "much to", "cut off");
        p.mode = ProbeMode::Run;
        p.target = child;
        p.aim += Vector3::UP;
        check(Lua.call("mode_of", entity) == "Run".into(), "seen from Lua");
        check(world.get::<Light>(entity).is_none() && world.has::<Probe>(entity) && world.count::<Probe>() == 1 && world.get::<Probe>(Entity::NONE).is_none(), "get");
        world.set(child, Probe { speed: 9.0, lives: 1, ..Default::default() });
        let (mut sum, mut n) = (0.0, 0);
        for (e, probe, _) in world.each::<(Probe, Transform)>() { sum += probe.speed; n += 1; world.remove::<Probe>(e); }
        check(n == 2 && sum == 14.0 && world.count::<Probe>() == 0 && world.each::<Probe>().count() == 0, "each");
        fails(|| { let _ = p.speed; }, "has no Probe any more");
        Lua.set("done", true);
    }
}
entity_script!(Item);
