# Scatter: trees, grass and rocks

A **Scatter** component draws thousands of copies of one model in a few draw calls. The copies are not entities (so a forest does not fill the Scene panel), they live in a `.scatter` file next to the scene.

## In the editor

1. Add an entity, then **Add component > Scatter**. Set **Model** (a `.glb`, `.gltf` or `.obj`), optionally a **Material**, and **Cull distance** (copies further away are not drawn; 0 = no limit). **Data** is the file the copies are saved in.
2. Open **Terrain Tools**, tick **Brush places Scatter copies**, and paint on the terrain. Density is copies per 100 m², **Steepest** keeps copies off cliffs. **Shift + paint** removes copies. One stroke is one undo step.
3. Save the scene: the `.scatter` file is written with it.

With several Scatter entities, select the one to paint on (otherwise the first one is used).

## From Lua

```lua
local trees
for e in world:each("Scatter") do trees = e end         -- an entity with a Scatter component (the scene's terrain is used automatically)
Scatter.Fill(trees, 0, 0, 200, 200,                     -- x1, z1, x2, z2: a rectangle
             4,          -- copies per 100 m2
             0.8, 1.4,   -- smallest and largest size
             30,         -- steepest ground, degrees
             0, 0,       -- lowest and highest ground in metres (both 0: any height)
             2.5,        -- no two closer than this (0: none)
             42)         -- the same seed gives the same forest
Scatter.FillCircle2(trees, vector3(50, 0, 50), 20, 3, 1, 1, 90, 0, 0, 0, 7)   -- a round patch
Scatter.Add(trees, vector3(10, 0, 10), 0.5, 1.2)                               -- one copy: position, turn (radians), size
print(Scatter.Count(trees))
Scatter.Erase(trees, vector3(10, 0, 10), 5)                                    -- clear around a point
Scatter.Clear(trees)
Scatter.Save(trees)                                                         -- write the .scatter file
```

## Good to know

- Copies cast shadows (the sun's and point and spot lights'), as far as their `cull_distance` from the camera; a baked sun map includes all of them. They are not solid (add colliders to a few big trees as normal entities).
- Use even scaling: lighting on a copy that is stretched in one direction is slightly off.
- Culling and chunks: copies are grouped in 32 m squares, and a square is skipped as a whole when it is out of view.
