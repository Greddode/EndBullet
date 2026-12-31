# Rust scripting

Scripts can be Rust files (`.rs`), next to the other languages in the same game. They have the same functions, run as fast
as the engine itself, and can use crates. Everything in [[Lua Scripting]] applies; this page is about what looks different.
Building, playing in a window of its own and exporting work as described in [[C++ Scripting|Cpp-Scripting]].

## What you need

Rust (cargo). In the editor, **Edit > Settings > Build tools** shows whether it was found. On Windows press **Get Rust** there
(or pick it in the installer). On Linux the same place has the command that installs it.

## A script

In the Files panel choose **New Rust script**, or pick it under **New** on a Script component.

```rust
// assets/scripts/spin.rs
use endbullet::prelude::*;

struct Spin { entity: Entity, speed: f32 }

impl EntityScript for Spin {
    keep!(speed);

    fn new(entity: Entity) -> Self { Spin { entity, speed: 2.0 } }

    fn start(&mut self) { log!("hello from {}", world.name(self.entity)); }

    fn update(&mut self, dt: f32) {
        if let Some(mut t) = world.get::<Transform>(self.entity) {
            t.position.y += self.speed * dt;
        }
    }
}
entity_script!(Spin);
```

Each file has one script. The functions the engine calls are those of Lua: `start`, `update`, `stop`, `reload` and the `on_...`
events. Every `.rs` file in `assets` is a module without a `mod` of yours: `assets/scripts/util.rs` is `crate::scripts::util`.

When a build ends while the game runs, the game takes up the new code. The fields in `keep!(...)` keep their values: numbers,
`bool`, vectors, entities, `String`, and `Vec`, arrays and `Option` of these. Then `reload` is called if the script has it,
else `start`.

## Coming from Lua

| Lua | Rust |
|---|---|
| `world:get(e, "Transform")` | `world.get::<Transform>(e)`, an `Option` |
| `world:add(e, "RigidBody")` | `world.add::<RigidBody>(e)`, or `world.set(e, RigidBody { mass: 2.0, ..Default::default() })` |
| `for e, t in world:each("Transform") do` | `for (e, mut t) in world.each::<Transform>()` |
| two components | `for (e, mut t, body) in world.each::<(Transform, RigidBody)>()` |
| `nil` | `None`, or `NIL` where any value goes |
| lists count from 1 | lists count from 0 |
| `local ok, why = shop:buy(...)` | `let (ok, why) = shop.buy(...)` |
| a parameter left out | `None` |
| `{ mask = 1 }` | `QueryOptions { mask: Some(1), ..Default::default() }` |
| `Events.emit("door", e, true)` | `Events::emit("door", (e, true))` |
| `print(...)` | `log!("{x}")`, `log_warning!`, `log_error!` |

`Lua.get("score")`, `Lua.set("score", 5)` and `Lua.call("give_reward", e)` reach what your Lua scripts define. They give a
`Value`: `value.to::<i64>()` is an `Option`.

## Events

A closure gets what it has parameters for. It reaches its script through the entity:

```rust
let entity = self.entity;
Events::on("door", move |who: Entity, open: bool| {
    with_script(entity, |me: &mut Spin| if open { me.speed += 1.0 });
}, entity);
```

`with_script` also lets scripts use each other. It gives `None` if the entity has no such script, or while that script is
running.

## Mistakes

A call the engine refuses panics, and so do your own `unwrap` and array index mistakes. The script stops, with file and line in
the log, and the rest of the game goes on until the code is built again. `attempt(|| ...)` gives a `Result` instead. The engine can
only be used on the game's own thread.

## Crates

`native/Cargo.toml` is yours: add crates under `[dependencies]`.

## Completion in VS Code and others

With rust-analyzer, add the project once to its settings: `"rust-analyzer.linkedProjects": ["native/Cargo.toml"]`. Completion, the
documentation of every function and errors work after the first build.
