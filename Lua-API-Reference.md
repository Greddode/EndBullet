# Lua API Reference

The complete reference is the comment at the end of [`engine/include/engine/script.h`](https://github.com/Greddode/EndBullet/blob/main/engine/include/engine/script.h). It is also installed as `Lua-API.txt` next to the editor, so it always matches your version. This page is a summary.

## world

| Call | Does |
|---|---|
| `world:create()` | A bare entity |
| `world:spawn(name [, parent])` | A scene entity (Name, Transform, Hierarchy...) |
| `world:destroy(e)` | A scene entity and everything under it |
| `world:alive(e)` | bool |
| `world:add(e, "Type" [, t])` | Add a component and set the fields in `t`; returns its view |
| `world:get(e, "Type")` | Its view, or nil |
| `world:has(e, "Type")` / `world:remove(e, "Type")` | |
| `world:count("Type")` | Entities that have it |
| `world:each("A", "B", ...)` | Loop over entities with all of them (up to 8 types) |
| `world:name(e)` / `world:set_name(e, s)` | |
| `world:parent(e)` / `world:children(e)` / `world:set_parent(e, parent [, keep_world_position])` | |
| `world:position(e)` / `world:set_position(e, v)` | World position |

Entities are integers; "no entity" is `nil`. An unknown component type name is an error.

## Values

`vector2(x, y)`, `vector3(x, y, z)`, `vector4(x, y, z, w)`, `quaternion(x, y, z, w)`, `color(r, g, b [, a])` (0..255). Each also copies from a table or view.

## Component fields

bool is boolean; ints and floats are numbers; string and asset fields are strings; enums use their name; vectors and colours are views with `x y z w` or `r g b a`; arrays are indexed from 1. `pairs(view)` lists the fields.

## Engine functions

Functions marked `EB_SCRIPT` in the engine headers appear in tables by module: `Log.Print`, `Noise.Fractal3`, `Scene.Parent`, `Terrain.HeightAt`, `Input.KeyDown`, and so on. `Key.W`, `Key.SPACE` and `Mouse.LEFT/RIGHT/MIDDLE` hold the codes `Input.*` takes. `Terrain.*` raises an error while the scene has no terrain.

## Modules at a glance

Each has a section with examples in [[Gameplay Systems]], [[Tile Grid]] or [[Game UI]]. The precise signatures are in the comments of `game_runtime.h` and `script.h`.

| Table | For |
|---|---|
| `Physics` | `raycast`, `sweep`, `overlap`, `inside`, `impulse`, `wake`, `gravity`, `set_gravity` |
| `Prefab` | `spawn(path [, position [, parent]])` |
| `Nav` | `find(from, to [, partial])`, `nearest(point [, max])`, `walkable(a, b)`, `ready()`, `bake()`, `save(file)`, `load(file)`, `SetTarget(entity, point)`, `Stop(entity)`, `State(entity)` (see Navigation) |
| `Level` | `load(path [, {keep, build}])`, `add`, `current` |
| `Save` | `write`, `read`, `exists`, `delete`, `list`, `folder`; whole games: `game`, `load_game`, `info`, `register` |
| `Random` | `seed`, `int`, `float`, `chance`, `roll`, `pick`, `shuffle`, `state`, `set_state`, `new` |
| `Clock` | `set_mode`, `advance`, `now`, `time`, `schedule`, `every`, `cancel`, `pause`, `set_rate`, `set_scale`, `state`, `restore` |
| `Events` | `on`, `once`, `off`, `emit`, `post`, `clear`, `count` |
| `Stats` | `define`, `get`, `base`, `set_base`, `change`, `add_modifier`, `remove_modifier`, `remove_source`, `modifiers`, `list`, `dump`, `restore` |
| `Content` | `load`, `reload`, `kind`, `define`, `get`, `copy`, `has`, `ids`, `kinds`, `spawn`, `of`, `entities`, `find`, `data`, `forget` |
| `Grid` | `setup`, `set`, `get`, `fill`, `box`, `walkable`, `opaque`, `cost`, `neighbors`, `los`, `load_map`, `generate`, `build`, `to_world`, `to_cell` |
| `Inventory`, `Dialogue`, `Shop` | rules for items, conversations and stores |
| `Widgets` | `window`, `item_grid`, `scroll_list`, `dialogue_box`, `tooltip`, `shop_screen` |
| `Path`, `AI` | `Path.find`, `Path.reachable`; `AI.define`, `attach`, `detach`, `brain`, `take_turns` |
| `Scatter` | `Fill`, `FillCircle2`, `Add`, `Erase`, `Clear`, `Count`, `Save`: see [Scatter](Scatter) |
| `Audio` | `Play`, `PlayAt`, `PlayLoop`, `Stop`, `SetPosition`, `SetVolume`, `PlayMusic`, `SetBusVolume`, `SetBusMuted`, `SaveSettings`, `LoadSettings`, `ResetBuses`: see [Audio](Audio) |
| `Animator` | `Play(entity, clip, fade)` crossfades, `Clip`, `Fading`: see [Animation](Animation) |
| `AnimGraph` | `SetFloat(entity, name, v)`, `SetBool`, `Trigger`, `GetFloat`, `State(entity)`: see [Animation Graphs](Animation-Graphs) |
| `Water` | `LevelAt`, `Contains`, `Depth`: see [Water, Roads and Flattening](Water-Roads-and-Flattening) |
| `Terrain` | `HeightAt`, `NormalAt`, `Raycast`, `IsHole`, `HoleCount`, `SurfaceAt`, `LayerAt`, `SetLayerTint`, `LayerTint`, and for streamed worlds `IsLoadedAt`, `Regions`, `RegionCells`: see [Terrain Holes and Surfaces](Terrain-Holes-and-Surfaces) and [Terrain Streaming](Terrain-Streaming) |
| `UI` | see [Game UI](Game-UI) |
| `Input` | includes `SetMouseLocked(on)` and `MouseLocked()` |
| `Mesh` | `New`, `Shape`, `Shapes`, `FromOutline`, `Load`, and methods on meshes to edit, combine, sculpt, save and `Show` them: see [Mesh Tool](Mesh-Tool) |

## Script callbacks

Besides `start`, `update`, `stop` and `reload`, a script may define `on_collision(self, other)` (`other` is nil for the terrain), `on_trigger_enter(self, other)` and `on_trigger_exit(self, other)`, and, on a UI element, `on_pressed(self)`, `on_toggled(self, on)`, `on_text_changed`, `on_text_submitted(self, text)` and `on_value_changed(self, value)`.

## Embedding the VM from C

The same header describes `ScriptVM_Create`, `ScriptVM_RunFile`, `ScriptVM_Call`, `ScriptVM_Update` and reload functions, with optional memory and instruction limits. Bindings for your own C functions are generated by `engine/tools/bindgen` from `EB_SCRIPT` markers.
