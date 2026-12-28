# What is under the mouse

Scripts find the thing or the ground spot under the cursor (or any pixel of the game view) with these:

```lua
local hit = Physics.pick()                         -- under the mouse: { entity, point, normal, distance, terrain } or nil
local hit = Physics.pick(640, 360)                 -- under a pixel of the game view
local hit = Physics.pick({ mask = UNITS, models = true })   -- options as Physics.raycast, plus max_distance and models
if hit and hit.terrain then Orders.move(hit.point) end       -- entity is nil on the ground
local origin, dir = Physics.screen_ray()           -- the ray itself, to use with your own queries
local x, y = UI.mouse_position()                   -- the mouse in the game's pixels; nil outside the view
```

- `Physics.pick` returns the nearest collider or the terrain, like `Physics.raycast`, along the ray through the point. With `models = true` models that have no collider can be picked too (by their shape; the nearest wins).
- Point arguments are in the game view's pixels (the same space as `UI.entities_in_rect` and `Scene.world_to_screen`), whatever the window or the editor's Game panel size. The mouse is given only when it is inside the view.
- It looks through the main camera (perspective or orthographic). Check `UI.wants_mouse()` first when UI elements can sit over the world.
- In C: `Scene_ScreenRay(world, width, height, x, y, &origin, &direction)`, then `Physics_Raycast` or `Scene_Pick`.
