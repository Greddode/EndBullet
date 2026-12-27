# Box selection and screen points

`Scene_WorldToScreen(world, point, width, height, &out)` projects a world point through the main camera onto a screen of `width` x `height` pixels
(origin top left). It returns false, leaving `out` alone, when there is no camera or the point is behind it. From Lua the same function is generated
for scripts through `EB_SCRIPT`.

`Scene_EntitiesInRect(world, width, height, rect, with, out, max)` lists the entities whose world position is inside `rect` (any corner order, so a drag
can go in any direction). `with` is a component name; NULL or "" means entities with a Model. It writes up to `max` entities and returns how many match
in all. Call `Scene_UpdateTransforms` first.

```lua
local picked = UI.entities_in_rect(x0, y0, x1 - x0, y1 - y0)       -- units under the box
local soldiers = UI.entities_in_rect(x0, y0, w, h, "Health")        -- only those with a Health component
```
