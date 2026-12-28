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
- **The world**: terrain, navigation mesh with its blocked cells, squads, world cells with the changes made in them, dug voxels, and what was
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
- `Save.game` writes the content records and world cell changes of a parked level, not its script variables or timers. Save before leaving the
  level or after the return when those matter.
- A script that is changed while its level is parked gets its `reload` call when the level is back.
- In a multiplayer game the entities get new network ids when they come back.
