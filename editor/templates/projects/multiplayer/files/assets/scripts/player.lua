-- A player's character. It exists on every machine, and this script runs on each of them, but
-- only the one it belongs to reads the keyboard and walks it (Network.IsMine). Everywhere
-- else the engine moves it to where its owner has it.
--   WASD or the left stick move, Shift runs, Space jumps, the mouse looks, a click throws a ball

local Player = {}

local function follow_camera()
    for e, cam in world:each("FollowCamera") do return cam, e end
end

local function paint(self, c)
    if not c then return end
    local rgb = color(c[1], c[2], c[3], 255)
    for _, part in ipairs(self.world:children(self.entity)) do
        local model = self.world:get(part, "Model")
        if model and self.world:name(part) == "Body" then model.tint = rgb end
    end
end

function Player.start(self)
    self.mine = Network.IsMine(self.entity)
    self.spawn = vector3(self.world:position(self.entity))
    paint(self, Network.Get(self.entity, "color"))
    if self.mine then follow_camera().target = self.entity end
end

-- The host set or changed one of this entity's named values
function Player.on_network_changed(self, name, value)
    if name == "color" then paint(self, value) end
end

function Player.update(self, dt)
    if not self.mine then return end
    local cc = self.world:get(self.entity, "CharacterController")
    local cam = follow_camera()
    local playing = not Menu.open()
    if playing and not Input.MouseLocked() then Input.SetMouseLocked(true) end

    local right = playing and Input.ActionValue("move_right") - Input.ActionValue("move_left") or 0
    local forward = playing and Input.ActionValue("move_forward") - Input.ActionValue("move_back") or 0
    local s, c = math.sin(cam.yaw), math.cos(cam.yaw)
    local x, z = c * right - s * forward, -s * right - c * forward
    local length = math.sqrt(x * x + z * z)
    if length > 1 then x, z = x / length, z / length end
    cc.move = vector3(x, 0, z)
    cc.run = playing and Input.ActionDown("run")
    if playing and Input.ActionPressed("jump") then cc.jump = true end

    -- Balls are for everyone, so the host has to place them: ask it
    if playing and Input.MousePressed(Mouse.LEFT) then
        local flat = math.cos(cam.pitch)
        Network.SendHost("throw", -s * flat, math.sin(cam.pitch), -c * flat)
    end

    if self.world:position(self.entity).y < -20 then
        Network.Teleport(self.entity, self.spawn)       -- there at once, for the others too
        cc.vertical_speed = 0
    end
end

return Player
