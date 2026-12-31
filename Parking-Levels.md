# Parking a level

`Level.load(path, { park = "key" })` runs another level and keeps the one being left. `Level.resume("key")` drops the running level and brings the
parked one back. Both happen at the start of the next frame.

```lua
-- from the map into a battle and back
Level.load("battle.scene", { park = "map", keep = { player } })
-- ... later, when the battle ends:
Level.resume("map", { keep = { player } })
```

Pass `park` to `Level.resume` as well to swap two levels. `Level.parked()` returns the keys (at most 8) and `Level.discard(key)` forgets one.

## What comes back

A parked level rests in memory and goes on exactly where it was:

- **Entities** are the same ones, under the same handles, with every component as it was. A handle in a variable is still good after the return.
- **Scripts** keep their objects, so every variable is still there: tables, functions, coroutines and entity handles. This is so in every
  language: Lua, visual scripts, JavaScript, Python, C++ and Rust. `start` and `stop` are not called.
- **Timers and events** wait. A `Clock` job that a parked script made has as many ticks left as when the level was left, and so has a stat
  modifier with a duration. The functions a parked script gave to `Events.on` are not called, and go on hearing events after the return.
- **The world**: terrain, navigation mesh with its blocked cells, squads, fog of war, world cells with the changes made in them, dug voxels, and what was
  inside a trigger (it does not enter again).

A script that wants to know has two functions for it:

```lua
function M.on_parked(self) end     -- the level is about to be left; everything is still there
function M.on_resumed(self) end    -- the level is back
```

`level.resumed` is emitted with the level's path after a return. `level.loaded` is only for a level that was loaded.

## What to know

- While its level is parked an entity is not alive: `world:alive(e)` is false, and other scripts cannot read, change or destroy it.
- Entities passed in `keep` are not parked. They go along to the other level and their scripts run on.
- A time that a script noted itself with `Clock.now()` does not wait: the clock runs on in the other level. Use `Clock` jobs, or correct the time
  in `on_resumed`.
- `Level.discard`, or parking another level under the same key, stops the scripts of the forgotten level: their `stop` is called in the next frame,
  when the entity is already gone.
- A script that is changed while its level is parked gets its `reload` call when the level is back.
- In a multiplayer game the entities get new network ids when they come back.

## Saving the game while a level is parked

`Save.game("slot")` works at any time. While a level is parked it saves **every level whole**, the parked ones and the one running, so a game saved in
the middle of a battle goes on in the middle of that battle, and the map is there to resume afterwards:

- all entities with all their components, under the same handles, so a handle in a variable is still good after loading;
- the variables of the scripts. Tables, lists and objects keep their shape: what two scripts shared is still shared, and a table may refer to itself;
- `Clock` jobs that emit an event, with the ticks they had left, and stat modifiers with a duration;
- `Content.data()`, AI brains, squads, fog of war, dug voxels, world cell changes and what was inside a trigger;
- what the game changed in the world while it ran (see below).

`Save.load_game("slot")` puts it all in place at the start of the next frame. Everything that was there goes, entities passed in `keep` too, because the
saved ones take their place. `Level.resume` then works as if the game had never been closed.

When no level is parked, `Save.game` saves what it always did: the content entities and registered sections, and scripts start again after loading.
Pass `whole` to save the running level like a parked one: `Save.game("slot", { title = "Day 3" }, { whole = true })`.

### Changed ground, buildings and navigation

A battle may leave craters, ruins and new walls. These are in a saved game, for every level in it:

- **Ground**: heights, painted layers and holes, in a terrain of one file or of many regions, with overlays and decals. Only the parts that differ from the
  terrain's file are saved, so a few craters take a few kilobytes. The file itself never changes. (The picture for image decals is set again by the game.)
- **Buildings**: one that was destroyed stays gone, one that was added is there, one that was damaged is as damaged as it was. A mesh that a script made or
  cut with `Mesh` and put on an entity with `Show` is saved too, and in Lua so is a mesh in a script's variable.
- **Navigation**: a mesh made with `Navigation.bake()` or read with `Navigation.load()` while the game ran. Cells blocked by a `NavObstacle` follow the entity.
- **Tile maps and scatter**: cells set by `TileMap.Set` and `TileMap.Fill`, and trees and rocks that `Scatter.Erase`, `Scatter.Add` and the like removed or added.

```lua
-- a shell hits: a crater, burnt ground and one building less
Terrain.Raise(x, z, 4, -1.5)          -- 4 m wide each way, 1.5 m deep in the middle
Terrain.Paint(x, z, 5, 2, 0.8)        -- layer 2, 80% of it
world:destroy(tower)
Navigation.bake()                     -- when the way is free (or closed) for walkers now; it takes a while on a big level
```

`Terrain.Flatten(x, z, radius, height)` levels the ground, `Terrain.CutHole(x, z, radius, open)` opens or closes holes, and `Terrain.SetSample` and
`Terrain.SetHole` change a single sample. A building with a `NavObstacle` needs no bake: its cells are free again as soon as it is destroyed.

`Level.load` starts a level as its files have it, also when it is the level that was running. Tile maps and scatter
are shared by the levels that name the same file, so their changes stay until the game stops. If the terrain's file is edited later, for an update of the
game, an old save puts its changed blocks (16 by 16 samples) over the new ground; if its size changed, the changes are left out.

### Functions are not saved: `on_loaded`

A saved game holds data, not code. That way a save still loads after the scripts were improved. So what a script gave to the engine as a function has to be
given again. `start` is not called after loading; `on_loaded` is, once all variables are back:

```lua
local function listen(self)
    Events.on("turn.ended", function() self.turns = self.turns + 1 end)
end

function M.start(self)
    self.turns = 0
    listen(self)
end

function M.on_loaded(self)     -- from a saved game: self.turns is what it was
    listen(self)
end
```

The scripts of a parked level get `on_loaded` when that level is resumed, just before `on_resumed`. The log warns about a script that had functions in
`Events` or the `Clock` and has no `on_loaded`.

These are not in a saved game:

- handlers in `Events`, `Clock` jobs that run a function (one that emits an event is saved), coroutines, and a Wait that a visual script is in the middle of;
- functions made inside another function. A function that has a place, such as `table.sort` or one in a script's module table, is found there again;
- globals and variables at the top of a file (`local count = 0`). Keep them in `self`, or save them with `Save.register`;
- meshes that were baked for world cells while the game ran (`Navigation.bake_cells()` writes files instead);
- variables of scripts on entities that belong to a world cell: those scripts start again, as when the cell is loaded.

In the other languages:

| Language | What is saved |
| --- | --- |
| Lua, visual scripts | everything in `self`. An object made with `setmetatable` keeps its class if the class can be found from the script's functions or a global |
| JavaScript | the object's properties, with arrays, `Map`, `Set`, `Date` and typed arrays. Export a class so that its objects are found again. `#private` fields are not saved |
| Python | the attributes of `self`, with lists, dicts, tuples, sets and objects of classes at the top of a file |
| C++, Rust | the fields named in `EB_KEEP(...)` or `keep!(...)`; the others have the values of a new object |

Saves with whole levels are bigger: 5,000 units with a small script each take about 1 MB.
