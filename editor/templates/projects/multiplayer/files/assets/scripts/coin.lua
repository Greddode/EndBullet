-- A coin. It turns on every machine; the host sees who takes it, and when the host destroys a
-- shared entity it goes everywhere.

local Coin = {}

function Coin.start(self) self.angle = 0 end

function Coin.update(self, dt)
    local w = self.world
    self.angle = self.angle + 2 * dt
    w:get(self.entity, "Transform").rotation = quaternion(0, math.sin(self.angle / 2), 0, math.cos(self.angle / 2))
    if not Network.IsHost() then return end

    local at = w:position(self.entity)
    for e in w:each("NetworkEntity", "CharacterController") do
        local p = w:position(e)
        local dx, dy, dz = p.x - at.x, p.y + 0.9 - at.y, p.z - at.z
        if dx * dx + dy * dy + dz * dz < 1.44 then
            local score = "score " .. Network.Owner(e)
            Network.Set(nil, score, Network.Get(nil, score, 0) + 1)
            w:destroy(self.entity)
            return
        end
    end
end

return Coin
