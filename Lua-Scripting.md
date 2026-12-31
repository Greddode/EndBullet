# Lua Scripting

Game behaviour is written in Lua 5.4 scripts that you attach to entities. Nothing else needs installing.

## Workflow

1. Files > right-click > **New script** creates `assets/scripts/<name>.lua` with `start` and `update` ready.
2. Select an entity, **Add component > Script**, pick the file.
3. Right-click a `.lua` file > **Edit script** opens the built-in editor (Ctrl+F3). Ctrl+S saves, checks syntax and reloads. Mistakes are underlined as you type, and runtime errors show in the Log with line numbers.
4. Saving while the game plays reloads the script and keeps its values.

Prefer nodes to text? A `.vcode` file can stand in for a `.lua` file on the Script component: see [[Visual Scripting|Visual-Scripting]].

## Shape of a script

A script returns a table of functions. Each entity running it gets its own `self`, which already has `self.entity` and `self.world`.

```lua
local Bob = {}

function Bob.start(self)
    self.time = 0
    self.base = vector3(self.world:position(self.entity))
end

function Bob.update(self, dt)
    self.time = self.time + dt
    local y = self.base.y + math.sin(self.time * 2) * 0.5
    self.world:set_position(self.entity, vector3(self.base.x, y, self.base.z))
    if Input.KeyPressed(Key.SPACE) then Log.Print("jump!") end
end

function Bob.stop(self) end     -- entity died, lost the Script, or was disabled
function Bob.reload(self) end   -- after a hot reload of the file

return Bob
```

## Callbacks

Besides `start`, `update`, `stop` and `reload`, a script can define `on_collision(self, other)`, `on_trigger_enter(self, other)` and `on_trigger_exit(self, other)` for physics, and `on_pressed(self)` and friends on a UI element. Anything else, such as saves, items and AI, is in [[Gameplay Systems]].

## Components

Components are read and written in place, field by field:

```lua
local t = self.world:get(self.entity, "Transform")
t.position.y = t.position.y + 1
t.position = vector3(0, 2, 0)      -- set several parts at once
t.position = {y = 2}            -- missing parts are kept
local p = vector3(t.position)      -- views are references; copy to keep a value
```

`world:each` loops over every entity with the given components:

```lua
for e, tr, light in self.world:each("Transform", "Light") do
    -- ...
end
```

## The sandbox

Open: base, coroutine, table, string, math, utf8, and `os.clock/time/date/difftime`. Closed: `io`, `package`, `debug`, and the rest of `os`. `print()` writes to the Log.

## Debugging

The last row of the Log runs a Lua line in the playing game. F6 pauses and F7 steps a frame.

See the [[Lua API Reference]] for every function, [[Game UI]] for menus and HUDs, [[Gameplay Systems]] for the game toolkit and [[Tile Grid]] for tile levels.
