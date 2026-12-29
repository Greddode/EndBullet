# Overhead games: camera, selection, orders, fog of war, minimap, placement and speed

For strategy games, city builders and tactics: a camera that pans over a map, units you pick and order about, fog of war, a minimap, buildings that snap to a grid, and a game speed with pause. Nothing here belongs to one kind of game; use the parts you need. `bench_strategy` (a window) shows most of them over hills.

## Camera

Put `OverheadCamera` on an entity with a `Camera`. It looks at `focus` (a ground point) from `distance` metres away, turned `yaw` degrees and tilted `pitch` degrees down, and writes the entity's Transform every frame. A script moves the camera by changing `focus`, `yaw` or `distance`.

- **Pan:** WASD or the arrow keys, and the mouse at the edge of the view (`edge_margin` pixels; 0 turns it off). Farther away pans faster (`pan_speed` metres a second per metre of distance), and up the screen is always the way the camera looks.
- **Zoom:** the wheel, between `zoom_min` and `zoom_max`. With `zoom_to_cursor` the point under the mouse stays under it.
- **Turn:** Q and E, or hold the middle button and drag.
- **Stay inside the map:** with `clamp` the focus stays inside `min_x/min_z/max_x/max_z`, or inside the terrain when all four are 0. `follow_ground` keeps the focus on the terrain's height.
- The camera uses real time, so it still moves while the game is paused. It does nothing while the mouse is over UI that takes it, or a text box has the keys.

```lua
local rig = world:get(camera, "OverheadCamera")
rig.distance = 80
OverheadCamera.LookAt(x, z)                 -- jump there (the minimap does this)
local found, hit = OverheadCamera.CursorGround()   -- the ground point under the mouse (Physics.pick finds things too)
```

In C, `OverheadCamera_Step(world, terrain, dt, &input)` moves the rigs from an input you fill yourself.

## Selecting units

Put `Selectable` on a unit (`team`, the ring `radius`, an optional `type`). Then:

```lua
Selection.enable{ team = 0 }        -- clicks, box dragging, double clicks, number keys, rings under the selected
local units = Selection.get()
Events.on("selection.changed", function(list) ... end)
```

- **Click** selects the unit under the mouse, **shift-click** adds or removes it, a click on the ground clears. **Drag** draws a box and selects your team's units in it (shift adds).
- **Double-click** a unit selects every unit of the same type on screen. The type is `Selectable.type`, else its content id, else its model file.
- **Control groups:** Ctrl+1..9 stores the selection, 1..9 recalls it, Shift+number adds the selection to the group, and pressing the number twice quickly also moves the camera there.
- Rings are terrain decals, so only the first 62 or so selected units show one (decals are limited to 64 in all).
- By hand: `Selection.set`, `add`, `remove`, `toggle`, `clear`, `select_at(x, y)`, `select_rect(x0, y0, x1, y1)`, `select_same_type(unit)`, `assign_group(n)`, `recall_group(n, focus_camera)`.
- Selection and groups are saved by `Save.game`.

A game's own code must leave that camera alone: the starter game (the editor's built-in game and the C template) flies the main camera itself, but not one that has an `OverheadCamera`. If your `update` moves the camera, skip it when `OverheadCamera` is on the entity.

## Orders

```lua
Orders.enable{ team = 0 }           -- right click: move on the ground, attack a unit of another team; shift queues
Orders.move(units, point, queued)   -- many units spread around the point
Orders.attack(units, target, queued, { range = 3, interval = 1 })
Orders.patrol(units, { a, b, c }, queued)
Orders.hold(units, queued)
Orders.stop(units)
```

Each unit has a current order and a queue. An order without `queued` replaces everything; with it, it goes to the end. Moves use `Navigation.SetTarget` (the unit needs a `NavAgent`), so they go round obstacles; a move ends when the agent arrives or fails. An attack chases the target and, once within `range`, emits `orders.attack(unit, target)` every `interval` seconds: the game decides what a hit does. It ends when the target is gone. A patrol walks the points in a loop until it is replaced. A hold stands still until another order comes.

Events: `orders.started(unit, order)`, `orders.finished(unit, order, reason)` (`arrived`, `failed`, `target_gone`, `replaced`, `stopped`), `orders.idle(unit)`, `orders.waypoint`. `Orders.current`, `queued`, `count` and `waypoints` read the state. Orders move with the game's time, so they pause and speed up with it. They are saved by `Save.game`; the current order starts again where the unit stands when the game is loaded.

`Orders.show_markers()` puts a mark on the ground where the selected units are going. `Minimap.orders(element)` makes a right click on a minimap send the selection there.

## Fog of war

```lua
local size = Terrain.Size()
Fog.Setup(256, 256, 0, 0, size, size, 2)   -- cells wide and deep, the map's corner and size, teams
Fog.SetViewer(0)                           -- whose eyes the screen shows
Fog.Show(0)                                -- draw it on the terrain (overlay slot 0)
```

Every cell is *unexplored* (black), *explored* (seen once, drawn dimmed) or *in sight* for each team. An entity with `Vision` (`team`, `radius`, `eye_height`) uncovers the cells around it every `Fog.SetInterval` seconds (0.2). Sight is cast in rays over the terrain's heights, so a hill hides what is behind it; buildings and trees do not block sight. Cells of 1 to 2 m look best; the overlay is `width x height` numbers (up to 2048 a side) sent to the GPU once a frame it changes.

- `Fog.StateAt(team, x, z)` (0, 1, 2; -1 off the map), `Fog.Visible`, `Fog.Explored`, `Fog.ExploreAll(team, true)`, `Fog.Reveal(team, x, z, radius, eye_height)` for a flash of sight by hand.
- `Vision.hide_in_fog`: the unit's model is not drawn (`Model.hidden`) while the viewing team cannot see where it stands. Give an enemy `Vision` with `radius` 0 to hide it without letting it see.
- Run `Fog.RefreshHeights()` after the terrain changes shape.
- The explored cells are saved by `Save.game`. A level that is loaded from a save may call `Fog.Setup` in `start` as usual; it begins with what was explored.
- Fog belongs to its level: another level starts without any, so call `Fog.Setup` in each level that has it. A parked level gets its fog back when it is resumed.
- `Fog.Clear()` takes it all away: hidden units are drawn again and the ground is no longer dark.
- Fog hides things on screen only; it does not stop a script from reading a unit's position.

## Minimap

```lua
Minimap.Bake(256, 0, 0, size, size)        -- pixels a side, then the map's corner and size
local map = UI.create("Minimap", "Map", canvas)
```

The `Minimap` element draws the baked ground (coloured by height and slope), the viewer's fog, a marker for every entity with a `MapIcon` (`color`, `size`, `team`, `hide_in_fog`, `square`), and an outline of what the camera shows. The left button (held, too) moves the camera there; the right button, and the left too, call `on_map_clicked(self, button)` (or `UI.connect(map, "map_clicked", fn)`), with the place in `click_x` and `click_z` on the element's `Minimap` component. Bake again after the terrain changes.

## Placing buildings

```lua
Placement.setup{ cell = 2, origin = vector3(0, 0, 0), max_slope = 25, max_height_diff = 1.0, team = 0 }
local house = { size = { 2, 2 }, prefab = "prefabs/house.prefab", height = 4 }
Placement.start(house)                     -- a preview follows the mouse
```

The preview snaps to the grid (any size in cells, `R` turns it a quarter), is tinted green where it fits and red where it does not, and shows its footprint on the ground. Left click places (shift keeps going), right click or Escape cancels. While the preview shows, those clicks do not also select units or give them orders. A spot is refused when it is `outside` the terrain, `blocked` by another building, `steep`, `uneven` across the footprint, or (with fog) `unexplored`; your own `check(x, y, rotation, cells)` may refuse too. The building gets a `NavObstacle` the size of its footprint (`blocks = false` leaves it out), so units walk round it; `on_place(entity, x, y, rotation)` and the event `placement.placed` tell the game. A building you destroy frees its cells.

`Placement.can_place(def, x, y, rot)`, `place`, `cell_for`, `center`, `occupy(entity, x, y, w, h)` (for buildings already in the scene), `preview(x, y)` and `confirm()` work without the mouse. The grid is the game's own: it is separate from `Grid`, which is for tile levels.

## Game speed

```lua
GameSpeed.Set(2)            -- 0 to 16
GameSpeed.Pause(true)       -- keeps the speed to return to
GameSpeed.Step()            -- while paused: the next frame runs once, at 1/60 s
```

Scripts, physics, navigation, timers, the Clock, animation graphs and a C game's `update(dt)` all get the time times the speed. The UI, the camera rig, the fog's refresh and the sound settings keep real time, so you can look round and give orders while paused (orders wait for the game to run). `GameSpeed.RealTime()` counts real seconds. Physics runs at most 4 steps a frame, so a slow computer at 8x or more falls behind. The speed is not saved. It stays the same when another level is loaded, and is back to 1 and not paused each time the game starts. `Clock.set_scale` still works on top of it.
