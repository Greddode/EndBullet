-- A starter script for @NAME@. To use it: select an entity, Add component > Script, and
-- pick assets/scripts/spin.lua in its list (or drag it there from the Files panel). Press
-- Play (F5): the entity turns. Edit this file while playing and the change is picked up at
-- once (self keeps its values).
--
-- A script returns a table of functions; each entity running it gets its own 'self'.
-- The whole Lua API is described in Lua-API.txt next to the editor (or, in the engine's
-- source, at the end of engine/include/engine/script.h).

local Spin = {}

function Spin.start(self)
    self.speed = 1.5          -- radians a second
    self.angle = 0
end

function Spin.update(self, dt)
    self.angle = self.angle + self.speed * dt
    local t = self.world:get(self.entity, "Transform")
    local h = self.angle / 2                 -- a turn about the up axis, as a quaternion
    t.rotation = quaternion(0, math.sin(h), 0, math.cos(h))
end

function Spin.reload(self)
    print("spin.lua reloaded")
end

return Spin
