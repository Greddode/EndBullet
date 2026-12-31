# Gameplay Systems

The engine gives Lua a toolkit for building a whole game. Most of it runs when the game starts, so a plain Lua project can use all of it. Every call is listed in the comment of [`game_runtime.h`](https://github.com/Greddode/EndBullet/blob/main/engine/include/engine/game_runtime.h); this page is the guided tour.

## Physics

Joints (hinges, sliders, ropes, springs) are on their own page: [[Physics Joints|Physics-Joints]].

Physics runs at 60 steps a second over every Collider and RigidBody, with the terrain as ground. A **shape** is `{type = "sphere", center, radius}`, `{type = "capsule", a, b, radius}` or `{type = "box", center, half}` in world space. Every query takes an optional last argument `{mask, ignore, triggers = true, terrain = false}`.

```lua
local hit = Physics.raycast(origin, dir, 20)       -- nil, or {entity, point, normal, distance, terrain}
local near = Physics.overlap({ type = "sphere", center = pos, radius = 3 })
local move = Physics.sweep(capsule, vector3(0, 0, 1))  -- first hit along a move, with fraction 0..1
Physics.impulse(box, vector3(0, 5, 0))
```

Also `Physics.inside(trigger)`, `Physics.wake`, `Physics.gravity` and `Physics.set_gravity`.

Scripts get `on_collision(self, other)`, `on_trigger_enter(self, other)` and `on_trigger_exit(self, other)`. Set `is_trigger` on a Collider (in the Inspector) to make a trigger volume. Triggers also emit the events `trigger.enter` and `trigger.exit`.

## Levels and saves

```lua
Level.load("scenes/cave.scene", { keep = { player, hud } })   -- next frame; kept entities survive
Level.add("scenes/props.scene")                                -- adds a scene now
Prefab.spawn("assets/prefabs/crate.prefab", vector3(1, 0, 2))
```

A level scene with a Terrain entity naming another `.terrain` file swaps the ground; one without leaves the level with no ground. `Level.current()` gives the last path loaded (an empty string before the first `Level.load`).

**Save files** hold Lua tables of numbers, strings, booleans and tables:

```lua
Save.write("settings", { volume = 0.8 })
local s = Save.read("settings")       -- nil if missing
```

`Save.exists`, `Save.delete`, `Save.list` and `Save.folder` too. The old file is kept as `.bak`. In Play, saves go to `<project>/.saves`; an exported game uses its data folder.

**Whole games**: `Save.game("slot1", { title = "Floor 3" })` stores the level, content entities, remembered levels, `Random`, `Clock` and every section you registered with `Save.register(name, { save = fn, load = fn })`. `Save.load_game("slot1")` brings it all back, and `Save.info(slot)` reads the label for a load screen.

## Random, Clock, Events, Stats

**Random** gives repeatable random numbers (the same seed, the same numbers everywhere): `Random.seed(n)`, `Random.int(1, 6)`, `Random.float`, `Random.chance(0.25)`, `Random.roll(2, 6, 1)` (2d6+1), `Random.pick(list)`, `Random.shuffle(list)`. `Random.new(seed)` makes a separate stream, and `Random.state()` saves one.

**Clock** counts game time in ticks and schedules jobs. `Clock.set_mode("realtime")` runs by itself; `"turn"` moves only when you call `Clock.advance(ticks)`, running every job due in that span in order.

```lua
Clock.schedule(60, function() Log.Print("a second later") end)
Clock.every(600, "wave.spawn")        -- emits that event every 10 s
```

Also `Clock.now`, `Clock.pause`, `Clock.set_rate`, `Clock.set_scale`, `Clock.cancel`.

**Events** is a bus: `Events.on("door.open", fn)`, `Events.emit("door.open", e)`, `Events.post` (next frame), `Events.once`, `Events.off`. Names may end in `.*`, and `"*"` matches everything. Pass an owner entity as a third argument and the handler goes away when it dies. The engine emits `collision`, `trigger.enter`, `trigger.exit`, `level.loaded`, `stat.changed`, `game.saved`, `game.loaded` and `frame` (every frame).

**Stats** are named numbers on an entity, with modifiers:

```lua
Stats.define(hero, "hp", { base = 30, min = 0, max = 30 })
Stats.define(hero, "attack", 5)
local id = Stats.add_modifier(hero, "attack", "percent", 0.5, { source = "ring", duration = 600 })
Stats.change(hero, "hp", -4)
print(Stats.get(hero, "attack"))       -- 7.5
Stats.remove_source(hero, "ring")
```

The value is `(base + flat) * (1 + percent) * mult`; a `set` modifier overrides it; it is kept within min and max.

## Content registry

Items, monsters and anything else you define by **data** live in `.json` or `.lua` files shaped `{ kind = { id = { fields } } }`, listed in `project.json` as `"content": "data/items.json,data/monsters.lua"` or loaded with `Content.load(path)`. A `_kinds` entry gives defaults and required fields per kind.

```json
{ "_kinds": { "monster": { "defaults": { "sight": 6 }, "required": ["name"] } },
  "monster": { "rat": { "name": "Rat", "prefab": "assets/prefabs/rat.prefab",
                        "stats": { "hp": 8, "speed": { "base": 3, "min": 0 } } } } }
```

```lua
local rat = Content.spawn("monster", "rat", vector3(4, 0, 4))   -- entity with its stats
Content.get("item", "potion")                                 -- shared: do not change
Content.data(rat).looted = true                               -- saved with the entity
```

Also `Content.copy`, `has`, `ids`, `kinds`, `of(e)`, `entities`, `find`, `define`, `reload`. A `ContentRef` component (kind, id) in the Inspector turns a scene entity into content. **Levels remember their content**: a monster killed in a level stays dead when you return. `Content.forget()` clears that for a new game.

## Inventory, Dialogue, Shop

These are rules with no UI.

```lua
local bag = Inventory.new(20)
bag:add("potion", 3)               -- returns how many did not fit
bag:count("potion"); bag:remove("potion", 1)
Inventory.transfer(bag, 1, other, 4)
```

Items are Content of kind `item` (`name`, `description`, `icon`, `stack`, `value`, `sellable`). `Inventory:to_table()` and `load_table` are for `Save.register`.

**Dialogue** is a tree of nodes with choices, conditions and actions:

```lua
Dialogue.define("smith", { start = "hello", nodes = {
    hello = { speaker = "Smith", text = "Need something, {ctx.name}?",
              choices = { { text = "Show me your wares", ["goto"] = "shop" },
                          { text = "Bye" } } },
    shop  = { speaker = "Smith", text = "Take a look.", ["do"] = "open_shop" },
} })
local talk = Dialogue.start("smith", { name = "Ana" })
talk:choose(1)
```

`Dialogue.condition(name, fn)` and `Dialogue.action(name, fn)` name functions for `if` and `do`. Flags: `Dialogue.set_flag`, `Dialogue.flag` (saved by `Save.game`). Events: `dialogue.started`, `dialogue.node`, `dialogue.ended`.

**Shop**:

```lua
local shop = Shop.new{ stock = { { item = "potion", price = 10, qty = 5 } }, buy_rate = 1, sell_rate = 0.5 }
local ok, why = shop:buy(bag, "potion", 1)   -- why: "no_money", "out_of_stock", "no_room"...
shop:sell(bag, 3)
```

Events `shop.bought` and `shop.sold`.

## Widgets

Ready-made UI over the [[Game UI]] elements. They only build entities, so you change the look by editing them.

```lua
local win  = Widgets.window(canvas, "Inventory", 100, 80, 360, 300)
local grid = Widgets.item_grid(win.body, bag, { columns = 5, size = 56, tooltip = Widgets.tooltip(canvas) })
local box  = Widgets.dialogue_box(canvas, { speed = 40 })
box:show(talk)
Widgets.shop_screen(canvas, shop, bag)
```

Also `Widgets.scroll_list(parent, x, y, w, h)`. Item grids support drag and drop between slots, or click one slot then another. Events: `slot.clicked`, `slot.dropped`.

## Path and AI

`Path.find(sx, sy, gx, gy, opts)` is A\* on the [[Tile Grid]] (or your own rules via `walkable`, `cost` and `blocked` callbacks) and returns the cells to walk. Options include `diagonals`, `adjacent`, `max_cost`, `max_nodes`. `Path.reachable(sx, sy, budget)` lists cells you can reach.

AI brains are state machines:

```lua
local brain = AI.attach(monster, "hunter", { target = player, sight = 6, speed = 2 })
```

Built-in behaviours: **hunter** (wanders near home, chases a target it sees, emits `ai.attack`, goes home when it loses it), **patrol** (follows `cfg.route`, chases when it sees the target), **flee** (runs from a target to a far hidden cell) and **ranged** (keeps a distance with a clear line and emits `ai.shoot`). Define your own with `AI.define(name, { states = { ... } })`. In `realtime` Clock mode brains think every `interval` seconds; in `turn` mode nothing moves until you call `AI.take_turns()`.
