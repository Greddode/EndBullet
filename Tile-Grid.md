# Tile Grid

The Grid is for games on squares: roguelikes, tactics, puzzle and board-style games, or any level built from tiles. Every tile is an **entity** with a `ContentRef` (what kind of tile it is) and a `GridCell` (x, y, floor). So tiles show in the Scene panel, can be prefabs with models and colliders, and levels remember them.

## Define tiles

Tiles are Content ([[Gameplay Systems]]) of kind `tile`, in a `.json` or `.lua` file listed in `project.json`:

```json
{ "content": "data/tiles.json" }
```

```json
{ "tile": {
    "floor": { "prefab": "assets/prefabs/floor.prefab" },
    "wall":  { "prefab": "assets/prefabs/wall.prefab", "solid": true },
    "glass": { "prefab": "assets/prefabs/glass.prefab", "solid": true, "opaque": false },
    "mud":   { "prefab": "assets/prefabs/mud.prefab", "cost": 3 }
} }
```

`solid` blocks walking. `opaque` blocks sight (default: same as solid). `cost` is the price of walking there for pathfinding (default 1).

## Set up and edit

```lua
Grid.setup{ cell = 2, floor_height = 3 }   -- metres; where cell 0,0 is: origin = vector3()
Grid.set(3, 4, "wall")
Grid.fill(0, 0, 9, 9, "floor")
Grid.box(0, 0, 9, 9, "wall")               -- an outline
print(Grid.get(3, 4), Grid.walkable(3, 4), Grid.opaque(3, 4))
local x, y, floor = Grid.to_cell(player_position)
local pos = Grid.to_world(x, y)            -- the centre of a cell
```

Also `Grid.entity`, `Grid.definition`, `Grid.clear`, `Grid.clear_all`, `Grid.cells`, `Grid.bounds`, `Grid.cost`, `Grid.neighbors(x, y [, diagonals [, only_walkable]])` and `Grid.line_of_sight(x0, y0, x1, y1)` for a line of sight blocked by opaque tiles.

## Maps drawn in text

```lua
Grid.load_map([[
#######
#..@..#
#..M..#
###.###
]], {
    ["#"] = "wall",
    ["."] = "floor",
    ["@"] = { tile = "floor", mark = "start" },
    ["M"] = { tile = "floor", spawn = { "monster", "rat" } },
})
```

`load_map` takes a file or text and returns `{ w, h, marks, spawned }`.

## Generated levels

```lua
local layout = Grid.generate{ w = 40, h = 30, rooms = 8, seed = 42 }
Grid.build(layout, { floor = "floor", wall = "wall" })
-- layout.start, layout.exit, layout.rooms, layout.floor[y][x]
```

Rooms are always connected, and the same seed gives the same level. Pass `random = Random.new(n)` instead of a seed to use your own stream.

## Pieces: hand-made rooms

A **piece** is a small room you build yourself, saved as a `.piece` file. The generator joins pieces door to door, so a generated level is made of your own rooms instead of plain rectangles.

In the editor: use the **Tiles** tool, paint a room, choose **Select cells**, drag over it, type a name and press **Save selection as piece**. It is saved to `data/pieces/<name>.piece` and listed in `project.json` under `"pieces"`. **Put down piece** stamps it again (R turns it).

A `.piece` file is JSON, so you can also edit it by hand:

```json
{ "rows": [ "#####", "#@..#", "##.##" ],
  "legend": { "#": { "tile": "wall", "solid": true },
              ".": "floor",
              "@": { "tile": "floor", "mark": "chest" } },
  "tags": ["special"], "weight": 1, "rotate": true, "min": 0, "max": 1 }
```

`solid` cells are not walkable. `spawn = {"monster","rat"}` in a legend entry spawns something, `mark` names a cell. **Doors** are the walkable cells on the piece's edge (or list them with `"connectors": [{"x":2,"y":2,"side":"S"}]`; sides are N, E, S, W).

```lua
Pieces.load("data/pieces/crypt.piece")              -- or list it in project.json "pieces"
Grid.stamp("crypt", 10, 10, 1)                      -- by hand: top-left cell, quarter turns
local layout = Grid.generate{
    pieces = { "crypt", "#room" },                  -- ids, or "#tag" for every piece with that tag
    count = 12, w = 80, h = 60, seed = 7,
    start = "entrance", required = { "boss_room" }, -- the first piece, and pieces that must appear
    corridor_max = 3,                               -- 0 = pieces touch
}
Grid.build(layout, { floor = "floor", wall = "wall" })
-- layout.pieces, layout.marks (by name), layout.open (doors that lead nowhere; they get walled in)
```

`min` and `max` limit how many times the generator uses a piece (`max = 1` for a one-off special room). The same seed always gives the same level.

## Levels built by code

```lua
Level.load("level_1", { build = function(name)
    local layout = Grid.generate{ w = 40, h = 30, rooms = 8, seed = 7 }
    Grid.build(layout, { floor = "floor", wall = "wall" })
end })
```

The level starts empty and `build` fills it the first time. On later visits, and after loading a save, the remembered entities come back instead, so a killed monster stays dead. A scene file works the same: `Level.load("level.scene")`.

## Painting by hand

In the editor, the **Tiles** button in the viewport toolbar turns on the tile tool (see [[Editor Guide]]). Paint, erase or fill rectangles, turn tiles, choose the floor. The game's Grid reads the cell size and floor height saved in `project.json`.

## Walking and thinking

`Path.find` and the `AI` behaviours work on the Grid's cells by default. See [[Gameplay Systems]].
