#ifndef ENGINE_GAME_RUNTIME_H
#define ENGINE_GAME_RUNTIME_H
#include "engine/game_api.h"
#include "engine/script.h"

// What a host (the editor's Play mode, a game's own program) runs around a game: Lua
// scripts and physics over the game's world. A frame is
//
//     GameRuntime_PreUpdate(&host, dt);      // the UI's input and events, scripts: update(self, dt)
//     api->update(state, &host, dt);         // the game
//     GameRuntime_PostUpdate(&host, dt);     // physics, then collision callbacks
// and after the game's draw(), the UI (gui.h) is drawn over it: by App's overlay in a game's
// own program (GameRuntime_Start sets it), by GameRuntime_DrawUI in the editor.
//
// PHYSICS runs at a fixed 60 steps a second (at most 4 a frame) over every Collider and
// RigidBody, with the terrain as ground and mesh colliders taking triangles from
// host->models. A body's Transform is written back after each step. Then every
// CharacterController moves and every FollowCamera follows (character.h).
//
// LUA gets a Physics table. A SHAPE is { type = "sphere", center, radius } or
// { type = "capsule", a, b, radius } or { type = "box", center, half [, rotation] }, in world space.
// OPTS (every query takes them last, all optional): { mask = layers, ignore = entity,
// triggers = true (also hit trigger colliders), terrain = false (leave the ground out) }.
//   Physics.raycast(origin, dir [, max_dist [, opts]])
//                              nil, or { entity, point, normal, distance, terrain } (entity nil: the terrain)
//   Physics.sweep(shape, motion [, opts])   sphere or capsule moved by motion: nil, or the first hit
//                              (as raycast, with fraction 0..1 of the motion)
//   Physics.overlap(shape [, opts])   array of the entities touching the shape; second result: touches the ground
//   Physics.inside(trigger)    array of the entities now inside a trigger collider
//   Physics.impulse(e, v)      adds v / mass to e's RigidBody velocity and wakes it
//   Physics.wake(e)            after setting a sleeping body's velocity yourself
//   Physics.gravity() / Physics.set_gravity(v)
// a Prefab table:
//   Prefab.spawn(path [, position [, parent]])   places a prefab (path or "guid:..."), returns its root
// a Level table (scenes as levels):
//   Level.load(path [, { keep = { e, ... }, build = fn }])   next frame: every root entity goes, except those that are or
//                              hold a kept one (the player, a HUD), and the scene is added
//   Level.add(path)            adds a scene now; returns its new roots
//   Level.current()            the path given to the last Level.load
//   Level.load(path, { park = "key" })   keeps the level being left (its entities, ground and navigation mesh) instead of dropping it
//   Level.resume("key" [, { keep, park }])   next frame: the parked level comes back as it was left (park: the running level is
//                              parked first, so two levels swap). Level.parked() lists the keys, Level.discard(key) frees one.
//                              Its entities keep their handles and its scripts their variables, timers and event handlers; meanwhile
//                              they are not alive and nothing is called. Scripts hear of it in on_parked and on_resumed, and the
//                              event level.resumed is emitted instead of level.loaded. See docs/parking-levels.md
//                              a scene with a Terrain entity naming another .terrain file swaps the ground (host->terrain,
//                              collisions and Lua follow); a scene with none leaves the level without ground
// a Save table (save files of Lua values: tables of numbers, strings, booleans and tables; vectors come
// back as plain tables, which vector3(t) accepts):
//   Save.write(slot, table)    true, or false and why (slot: letters, digits, _ and - up to 64; the old file
//                              is kept as .bak, a crash mid-save never loses it)
//   Save.read(slot)            the table, or nil     Save.exists(slot)   Save.delete(slot)
//   Save.list()                the slots, sorted     Save.folder()       where they live
//                              (a game: the game's data folder; Play in the editor: <project>/.saves)
//   Save.game(slot [, meta [, { whole = true }]])   the whole game; Save.load_game(slot) brings it back next frame. While a level is
//                              parked, or with whole, every level is saved whole: entities under the same handles, timers that emit
//                              events and the scripts' variables. Scripts then get on_loaded instead of start, to give their functions
//                              to Events and the Clock again. See docs/parking-levels.md
// a Random table (seeded, repeatable random numbers: PCG32; the same seed gives the same numbers everywhere):
//   Random.seed([n])              seeds the main stream (no n: from the time); returns the seed used
//   Random.int(lo, hi)  Random.int(n) (1..n)   Random.float([lo,] hi)   Random.chance(p)   Random.roll(n, sides [, bonus])  (2d6+1)
//   Random.pick(array)  Random.shuffle(array) (in place)   Random.state() / Random.set_state(s)   to save and resume a sequence
//   Random.new([seed])            another stream with the same functions as methods: local r = Random.new(5); r:int(1, 6)
// a Clock table (game time in ticks; a job scheduler; see gameclock.h):
//   Clock.set_mode("realtime" | "turn")   realtime: ticks run by themselves (Clock.rate() a second, default 60, times
//                              Clock.scale(), unless Clock.pause()d); turn: time moves only by Clock.advance(ticks)
//   Clock.advance(ticks)       runs every job due in that span, each at its own tick, in order; a move costing 10 does Clock.advance(10)
//   Clock.now()  Clock.time() (seconds)  Clock.ticks(seconds)  Clock.pending()  Clock.set_rate(n)  Clock.set_scale(s)  Clock.pause([on])
//   Clock.schedule(delay, fn | "event" [, data]) -> id    fn(tick) may return a delay to run again; or emit the event with (data, tick)
//   Clock.every(period, fn | "event" [, data]) -> id      repeats; fn returning false stops it, a number changes the period
//   Clock.cancel(id)           (a job may cancel itself)
//   Clock.state() / Clock.restore(t)   for save files: tick, mode, rate, scale and every job that emits an event
//                              (jobs that run a Lua function cannot be saved: counted in state.skipped)
// an Events table (a bus for game events; names like "door.open", handlers get the emit's arguments):
//   Events.on(name, fn [, owner]) -> handle   name "door.*" or "*" matches many; with an owner entity the handler goes when it dies
//   Events.once(name, fn [, owner])   Events.off(handle)   Events.clear([name])   Events.count([name])
//   Events.emit(name, ...)     calls the handlers now, returns how many ran (a failing handler is logged; the rest still run)
//   Events.post(name, ...)     the same at the start of the next frame
//   The engine emits: "collision"(a, b), "trigger.enter"(trigger, other), "trigger.exit"(trigger, other),
//   "level.loaded"(path), "stat.changed"(entity, stat, new, old), "game.saved"(slot), "game.loaded"(slot, meta).
// a Stats table (named numbers with modifiers on an entity; see stats.h):
//   value = (base + flat) * (1 + percent) * mult, "set" overrides, then kept within min / max / the max_stat's value
//   Stats.define(e, name [, base | { base, min, max, max_stat }]) -> value   (16 stats an entity; makes the Stats component)
//   Stats.get(e, name [, default])   Stats.base(e, name)   Stats.has(e, name)   Stats.list(e)
//   Stats.set_base(e, name, v)   Stats.change(e, name, delta)   (both return the new value)
//   Stats.add_modifier(e, name, "flat"|"percent"|"mult"|"set", value [, { source = "ring", duration = ticks }]) -> id
//   Stats.remove_modifier(e, id)   Stats.remove_source(e, source) -> count   Stats.modifiers(e [, name])
//   Stats.dump(e) / Stats.restore(e, t)   for save files (modifier times are clock ticks)
// a Content table (the content registry: items, monsters, anything a game defines by data; see content.c and
// engine/lua/content.lua). Definitions live in .json or .lua files shaped { kind = { id = { fields } } } (a .lua file
// returns that table), loaded with Content.load(path) or listed in project.json as "content": "data/items.json,data/monsters.lua".
// An optional "_kinds": { kind = { defaults = {...}, required = {"name"} } } says what every definition of a kind
// starts from and must have (a definition that lacks a required field is refused and logged). Each definition gets
// .id and .kind. The engine reads: prefab (what Content.spawn makes), name, stats = { hp = 30, speed = { base = 4, min = 0 } }.
//   Content.load(path) -> count   Content.reload()   Content.kind(kind, spec)   Content.define(kind, id, table)
//   Content.get(kind, id) (shared: do not change)   Content.copy(kind, id)   Content.has   Content.ids(kind)   Content.kinds()
//   Content.spawn(kind, id [, position [, parent]]) -> entity   (prefab or a bare entity, with a ContentRef, name and stats)
//   Content.of(e) -> kind, id, definition   Content.entities([kind [, id]])   Content.find(kind, id)
//   Content.data(e)            a table that belongs to the entity and is saved with it
// A ContentRef component (kind, id: set in the editor's inspector) turns a scene's entity into content, getting its
// definition's name and stats when the scene loads.
// LEVELS REMEMBER THEIR CONTENT: when Level.load leaves a level, its ContentRef entities (not the kept ones) are
// recorded (position, rotation, stats, data); when it loads again those replace the scene file's, so a monster killed
// there stays dead. Content.forget() clears it all for a new game (the next level change records nothing);
// Content.forget(path) clears one level.
// a Grid table (tile levels: engine/lua/grid.lua). Tiles are entities: content of kind "tile" (set with
// Grid.setup{ kind = }) with a GridCell component (x, y, floor), so they show in the editor, have prefabs and colliders,
// and levels remember them (Content). A tile's definition says what it is: solid = true (blocks walking), opaque (blocks
// sight, default = solid), cost (default 1), plus prefab / name as for any content.
//   Grid.setup{ cell = 2, floor_height = 3, origin = vector3(), kind = "tile" }   cell size (metres) and where cell 0,0 is
//   Grid.to_world(x, y [, floor]) -> vec3 (the cell's centre)   Grid.to_cell(pos) -> x, y, floor
//   Grid.set(x, y, tile [, { floor, rot }]) -> entity (replaces; rot = quarter turns)   Grid.get(x, y [, floor]) -> tile id
//   Grid.entity   Grid.definition   Grid.clear(x, y)   Grid.clear_all()   Grid.cells() -> array   Grid.bounds()
//   Grid.fill(x1, y1, x2, y2, tile)   Grid.box(x1, y1, x2, y2, tile)  (outline)
//   Grid.walkable(x, y)   Grid.opaque(x, y)   Grid.cost(x, y) (nil: not walkable)   Grid.neighbors(x, y [, diagonals [, only_walkable]])
//   Grid.line_of_sight(x0, y0, x1, y1)   a line of sight along cells, blocked by opaque tiles
//   Grid.load_map(file | text, legend [, { floor }]) -> { w, h, marks, spawned }   a map drawn in text; legend maps a character
//                              to a tile id or { tile, rot, spawn = {"monster", "rat"}, mark = "start" }
//   Grid.generate{ w, h, rooms, room_min, room_max, seed | random } -> layout   rooms joined by corridors, always connected, the same
//                              seed the same level; layout.floor[y][x], .rooms, .start, .exit
//   Grid.build(layout, { floor = "floor", wall = "wall" }) -> count   makes the tile entities (walls only beside floor)
// PIECES (engine/lua/pieces.lua): hand-made rooms and corridors as small text maps in .piece files (JSON: rows, legend,
// tags, weight, rotate, min, max, connectors), listed in project.json "pieces" ("data/pieces/crypt.piece, ...") or loaded by code.
//   Pieces.load(path [, id]) -> id   Pieces.define(id, def)   Pieces.get(id)   Pieces.has(id)   Pieces.ids([tag])   Pieces.clear()
//   Grid.stamp(piece, x, y [, rot [, { floor }]]) -> { x, y, w, h, marks, spawned, connectors }   puts a piece on the grid (rot quarter turns)
//   Grid.generate{ pieces = { "crypt", "#room" }, count = 10, w, h, start = "id" | "#tag", required = { ids }, corridor_max = 3, seed }
//                              joins pieces door to door (a corridor of 0..corridor_max cells between), rotated when allowed;
//                              layout also has .cells, .pieces, .marks, .open; Grid.build then makes the tiles, spawns and walls
// LEVELS MADE BY CODE: Level.load(name, { build = function(name) ... end }) needs no scene file: the level starts empty (no ground) and
// build fills it the first time (Grid.generate / Grid.build, Content.spawn); on later visits, and after Save.load_game, the
// remembered entities come back instead. Level.load("level.scene") is the same for hand-made levels; "level.loaded" follows
// either.
// and on Save, for whole games:
//   Save.game(slot [, meta]) -> true | false, why    level, content entities, remembered levels, Random, Clock and every
//                              registered section; meta is a table kept for the load screen (a title, a level number)
//   Save.load_game(slot [, { keep = { e, ... } }]) -> bool   loads its level (next frame; keep as for Level.load) and puts
//                              everything back; "game.loaded"(slot, meta). Every content entity comes from the save (kept ones
//                              too). A game saved before any Level.load goes back to the project's main_scene.
//   Save.info(slot) -> { meta, saved_at, level } or nil     Save.register(name, { save = fn, load = fn })  your own parts
//                              (inventory, quest log): save() returns a table, load(table) takes it back
//
// Inventory, Dialogue, Shop (rules, no UI) and Widgets (ready-made UI for them). Items are Content of kind "item"
// (name, description, icon, stack = most per slot (default 1), value, sellable = false); dialogues kind "dialogue".
//   Inventory.new(size [, { accept = fn(inv, slot, item) -> bool }]) -> inv     inv.money
//   inv:add(item, n) -> how many did not fit     inv:remove(item, n) -> removed     inv:count / has / free / room_for(item, n)
//   inv:get(slot) -> { item, n }     inv:set(slot, item, n)     inv:to_table() / inv:load_table(t)   (for Save.register)
//   Inventory.transfer(src, i, dst, j [, n]) -> bool   onto an empty slot, the same item, or swapping; "inventory.changed"(inv)
//   Dialogue.define(id, { start, nodes = { id = { speaker, text, choices = { { text, goto, if, do, once } }, next, do } } })
//   Dialogue.condition(name, fn(ctx)) / Dialogue.action(name, fn(ctx))   'if' and 'do' take a function or such a name
//   Dialogue.start(id | tree [, ctx]) -> runner: .speaker .text .choices ({ text, index }) .done; :choose(i) :advance()
//   Dialogue.set_flag(name, v) / flag(name)   text holds {flag} and {ctx.field}; flags are saved by Save.game
//   events "dialogue.started" / "dialogue.node" / "dialogue.ended"(runner)
//   Shop.new{ stock = { { item, price, qty } }, buy_rate, sell_rate } -> shop   price defaults to the item's value, qty to unlimited
//   shop:buy(inv, item [, n]) / shop:sell(inv, slot [, n]) -> true | false, "unknown" | "out_of_stock" | "no_money" |
//   "no_room" | "empty" | "not_wanted"     shop:price(item) / sell_price(item)     shop:to_table() / load_table(t)
//   events "shop.bought" / "shop.sold"(shop, item, n, gold)
//   Widgets.window(parent, title, x, y, w, h) -> { root, body, close }     Widgets.tooltip(canvas) -> { show(text, rect), hide() }
//   Widgets.item_grid(parent, inv, { x, y, columns, size, gap, tooltip, no_drag }) -> grid   shows each item's icon (its
//   "icon" path) and count; drag a stack to another slot, or click a slot and then another; "slot.clicked"(grid, slot),
//   "slot.dropped"(grid, slot, to_grid, to_slot); grid.on_click(grid, slot) replaces the click
//   Widgets.scroll_list(parent, x, y, w, h [, row_h]) -> list   list:add(text, fn) / clear() / scroll_to(row); the wheel scrolls it
//   Widgets.dialogue_box(parent [, { speed = 40 }]) -> box:show(runner)   types the text out (speed 0: at once; a click completes it)
//   Widgets.tooltip(canvas).show(text [, rect])   follows the mouse unless given a rect
//   Events "frame"(dt) every frame, for anything of your own that animates
//   Widgets.shop_screen(parent, shop, inv [, tooltip]) -> screen   click stock to buy, a slot of your grid to sell
//
// Path and AI, on the Grid's cells (or your own rules through callbacks).
//   Path.find(sx, sy, gx, gy [, opts]) -> { {x, y} ... }, cost | nil   A*: the cells to walk, start left out, goal last
//     opts: floor, diagonals (no corner cutting), walkable(x, y), cost(x, y), blocked(x, y), adjacent (stop next to the
//     goal), max_cost, max_nodes (4096)
//   Path.reachable(sx, sy, budget [, opts]) -> { {x, y, cost} ... } cheapest first, start included   Path.distance(...)
//   AI.define(name, { start, states = { name = { enter, think, exit } } })   states get the brain
//   AI.attach(entity, name | def [, cfg]) -> brain   cfg: target (entity or fn), sight, speed (cells/s), interval, wander, ...
//   brain.state / :set_state(s) / :cell() / :sees(e [, range]) / :distance_to(e) / :path_to(x, y [, opts]) / :move(path)
//   / :walking() / :wander(radius)    AI.detach(e) / AI.brain(e) / AI.occupied(x, y)
//   Real time (Clock mode "realtime"): brains think every cfg.interval (0.25 s) and walk their route. Turn mode: nothing moves
//   until AI.take_turns() - every brain thinks once and a move is one step. Built-in behaviour "hunter": wanders near home,
//   chases a target it sees, emits "ai.attack"(entity, target) next to it, goes home when it loses it. Also "patrol"
//   (cfg.route = { {x, y} ... }, pingpong, pause; chases when it sees the target), "flee" (runs from a target within cfg.fear,
//   to a far and hidden cell; "ai.fled") and "ranged" (holds cfg.min_range..cfg.range with a clear line and emits
//   "ai.shoot"(entity, target) every cfg.cooldown thinks). Also "ai.state"
//   (entity, state, from), "ai.moved"(entity, x, y), "ai.turn_done".
// and a UI table (gui.h). A script's callbacks:
//   on_collision(self, other)          its body starts touching something (other nil: the terrain)
//   on_trigger_enter(self, other)      a Collider with is_trigger on the entity: something entered it; also called on
//   on_trigger_exit(self, other)       the other entity's script, with the trigger as 'other'. Triggers see
//                                      every non-trigger collider on a layer in their mask.

// Makes host->scripts, host->physics and host->models for host->world, host->terrain and
// host->project (which must be set). limits may be NULL. In the editor (host->in_editor)
// changed scripts reload by themselves.
void GameRuntime_Start(GameHost *host, const ScriptVMOptions *limits);
void GameRuntime_PreUpdate(GameHost *host, float dt);
void GameRuntime_PostUpdate(GameHost *host, float dt);
// Draws the world's UI (gui.h) over the frame, host->width x host->height
void GameRuntime_DrawUI(GameHost *host);
// Stops the scripts (stop(self)) and frees the services; before the world goes.
void GameRuntime_Stop(GameHost *host);

#endif
