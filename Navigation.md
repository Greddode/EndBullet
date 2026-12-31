# Navigation

Agents (enemies, townsfolk, pets, anything that walks) need to know where they can go and how to get there. EndBullet bakes a **navigation mesh** from the level's colliders and the terrain, finds paths over it, and can walk an entity along a path for you.

## How it works

Baking looks down from above, cell by cell, and keeps every floor an agent could stand on: not too steep, with room for the agent's body (a capsule of the agent's radius and height) above it. Neighbouring floors are linked when an agent can walk between them: steps up to the step height, and ramps up to the maximum slope, are fine; walls and drops are not. Several floors in the same place (a bridge and the ground under it, a building's storeys) all work.

Everything is made from the **physics layers** you choose, so characters (which have colliders too) should be on a layer of their own and left out of the bake with the surface's layer mask.

## In the editor

1. Add a **NavSurface** component to an entity (Add component in the Inspector).
2. Set the box to bake with **Center** and **Size**, or press **Frame the level** to fit it around every collider.
3. Set the agent: **Agent radius**, **Agent height**, **Step height**, **Max slope** (degrees) and **Cell** (metres per cell: smaller finds narrower gaps and takes longer; 0.5 is a good start).
4. Press **Bake**. The result is written to the file in **Data** (default `navmesh/navmesh.navmesh`). Bake again after changing the level: it is not an undo step.
5. With **Show** on, the baked mesh is drawn in the viewport: blue lines mark where the walkable area ends, orange lines mark steps and ramps. The box is drawn while the entity is selected.

The game loads the file when it starts (and again for each level that has its own NavSurface). Export includes it with the other assets.

## Agents

Add a **NavAgent** component to an entity and send it somewhere:

```lua
Navigation.SetTarget(self.entity, vector3(24, 0, -8))   -- walks there along the shortest path
Navigation.Stop(self.entity)
print(Navigation.State(self.entity))                 -- 0 idle, 1 moving, 2 arrived, 3 failed
```

| Field | Meaning |
|---|---|
| Speed | Walking speed in m/s |
| Stopping distance | It has arrived when it is this close (flat distance) |
| Turn speed / Face move | It turns to face the way it walks, this many degrees per second (0: at once) |
| Partial | A target that cannot be reached: walk to the nearest point instead of failing |

If the entity also has a **CharacterController**, the agent steers it (the controller still does the walking, so slopes, steps, collisions and gravity behave as for the player). Without one, the agent moves the entity's Transform itself. Give agents a scene root, not a parent.

Path searching is shared out over frames, so that many agents given targets at once do not freeze the game: some stand for a few frames until their path is found. `Navigation.SetPathBudget(spans)` sets how much searching a frame may do (default 3,000, about 2 ms; 0 = no limit).

When an agent finishes, its script gets `on_nav_arrived(self)` or `on_nav_failed(self)`, and the events `nav.arrived` and `nav.failed` are emitted with the entity:

```lua
function Rat.on_nav_arrived(self) self.state = "sniffing" end
Events.on("nav.failed", function(e) Log.warn("stuck: " .. e) end)
```

An agent that stops getting closer for a second looks for another path; after three seconds it fails.

## Queries from Lua

```lua
local path = Navigation.find(from, to [, partial])   -- array of points, or nil: no path
local near = Navigation.nearest(point [, max_distance])  -- the closest walkable point, or nil
Navigation.walkable(a, b)                            -- can the straight line between them be walked?
Navigation.ready()                                   -- is a mesh loaded?
```

A path starts and ends on the mesh (the ends are snapped onto it) and is straightened: it only turns where the ground needs it to.

## Moving obstacles

Add a `NavObstacle` component to anything that should block agents without being baked in: a crate that gets pushed, a door, a parked cart. It has a shape (box or upright cylinder), a size, an offset from the entity, a margin and an Enabled switch. It follows the entity's transform, so moving, turning or scaling the entity moves the block.

- The mesh is not re-baked. Each frame the engine checks the obstacles and, only when one moved, marks (or frees) the cells an agent could not stand on, for the obstacles that came, went or moved only, so a change costs the same on a huge map as on a small one (the shape grown by the agent's radius and height). Paths avoid marked cells.
- Agents under way look for a new route when an obstacle changes near their way (a path no change touched is kept); if the way is closed they fail (`on_nav_failed`), or with `partial` walk as near as they can. A target inside an obstacle snaps to the nearest free cell. An agent already standing in an obstacle can still walk out.
- In the editor the obstacle's shape is drawn in orange and, when a NavSurface is shown, the cells it blocks are drawn in red.

```lua
Navigation.SetObstacle(door, false)          -- open: stops blocking
Navigation.SetObstacle(door, true)
Navigation.blocked(vector3(8, 0, 0))            -- is the cell there blocked right now?
```

## Baking from a script

For levels made by code (a generated level, say), bake after building them:

```lua
Level.load("scenes/cave.scene", { build = function() ... end })
-- later, once the level's colliders exist:
local ok, cells = Navigation.bake()          -- with the NavSurface's settings
Navigation.save("navmesh/cave.navmesh")      -- optional: keep it
Navigation.load("navmesh/cave.navmesh")      -- or load a saved one
```

## Notes and limits

- One mesh is active at a time (the first NavSurface in the scene). Agents of very different sizes need their own bake: bake for the biggest, or swap meshes with `Navigation.load`.
- The baked floors do not change when things move. Re-bake (`Navigation.bake()`) when the level itself changes; use `NavObstacle` for things that move around.
- Mesh colliders are included, as the physics sees them; a very detailed one slows baking, so give big models a simpler collision model.
- Path queries are fast but not thread-safe: use them from scripts or the main thread.
