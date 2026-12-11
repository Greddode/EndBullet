-- A coin: it spins and bobs, and is collected when the player walks into it.
-- Put this script on any entity with a Model (Add component > Script).

local Pickup = {}
local collected = 0              -- shared by every coin

function Pickup.start(self)
    self.angle = 0
    self.time = math.random() * 6           -- so the coins do not bob in step
    self.base = vec3(self.world:position(self.entity))
    self.radius = 1.2                       -- metres from the player's feet
end

function Pickup.update(self, dt)
    local w = self.world
    self.angle = self.angle + 2 * dt
    self.time = self.time + dt
    local t = w:get(self.entity, "Transform")
    local h = self.angle / 2                -- a turn about the up axis, as a quaternion
    t.rotation = quat(0, math.sin(h), 0, math.cos(h))
    t.position = vec3(self.base.x, self.base.y + 0.15 * math.sin(self.time * 3), self.base.z)

    for player in w:each("CharacterController") do
        local p = w:position(player)
        local dx, dy, dz = p.x - self.base.x, p.y + 0.9 - self.base.y, p.z - self.base.z
        if dx * dx + dy * dy + dz * dz < self.radius * self.radius then
            collected = collected + 1
            print("Coins: " .. collected)
            w:destroy(self.entity)
            return
        end
    end
end

function Pickup.reload(self)
    self.base = vec3(self.world:position(self.entity))
end

return Pickup
