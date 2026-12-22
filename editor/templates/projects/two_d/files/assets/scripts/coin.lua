-- A coin: bobs, and goes when the player reaches it.
local Coin = {}


function Coin.start(self)
    self.home = vector3(self.world:position(self.entity))
    self.time = self.home.x
end

function Coin.update(self, dt)
    self.time = self.time + dt
    self.world:set_position(self.entity, vector3(self.home.x, self.home.y + math.sin(self.time * 3) * 0.1, self.home.z))
end

-- its Collider2D is a trigger: the player's feet coming inside collects it
function Coin.on_trigger_enter(self, other)
    if self.world:name(other) ~= "Player" then return end
    for _, e in ipairs(self.world:children()) do
        if self.world:has(e, "Camera2D") then Camera2D.Shake(e, 0.12, 0.2) end     -- a small kick
    end
    self.world:destroy(self.entity)
end

return Coin
