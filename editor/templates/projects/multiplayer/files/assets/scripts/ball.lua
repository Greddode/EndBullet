-- A thrown ball. The host's physics moves it; the others see where it is. After a while the
-- host takes it away.

local Ball = {}

function Ball.start(self) self.time = 6 end

function Ball.update(self, dt)
    if not Network.IsHost() then return end
    self.time = self.time - dt
    if self.time <= 0 then self.world:destroy(self.entity) end
end

return Ball
