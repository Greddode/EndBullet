-- The player of @NAME@, moved from Lua. The engine's CharacterController does the walking
-- (slopes, steps, gravity); this script asks for the move, run and jump ACTIONS, which the
-- player can rebind (options.lua), and tells it where to go:
--   WASD or the left stick move (relative to where the camera looks), Shift runs, Space or
--   pad A jumps, the mouse or right stick turns the camera (that is the FollowCamera's job): it is locked and hidden while
--   playing; Tab lets it go (to use the UI), a click takes it again.
-- Edit it while playing and the change is picked up at once.

local Player = {}

-- The way the camera following this entity looks, in radians (0 looks down -Z)
local function camera_yaw(self)
    for _, cam in self.world:each("FollowCamera") do
        if cam.target == self.entity then return cam.yaw end
    end
    return 0
end

function Player.start(self)
    self.spawn = vector3(self.world:position(self.entity))
    self.fall_limit = -20          -- below this, back to the start
    Input.SetMouseLocked(true)
end

function Player.stop(self)
    Input.SetMouseLocked(false)
end

function Player.update(self, dt)
    local w = self.world
    local cc = w:get(self.entity, "CharacterController")

    if Input.KeyPressed(Key.TAB) then
        Input.SetMouseLocked(not Input.MouseLocked())
    elseif not Input.MouseLocked() and Input.MousePressed(Mouse.LEFT) then
        Input.SetMouseLocked(true)          -- a click on the game (not on a button) takes it back
    end

    local right = Input.ActionValue("move_right") - Input.ActionValue("move_left")
    local forward = Input.ActionValue("move_forward") - Input.ActionValue("move_back")
    if UI.visible(UI.find("Options")) then right, forward = 0, 0 end    -- the menu is open
    local yaw = camera_yaw(self)
    local fx, fz = -math.sin(yaw), -math.cos(yaw)       -- forward on the ground
    local rx, rz = math.cos(yaw), -math.sin(yaw)        -- right
    local x, z = rx * right + fx * forward, rz * right + fz * forward
    local len = math.sqrt(x * x + z * z)
    if len > 1 then x, z = x / len, z / len end         -- no faster along a diagonal

    cc.move = vector3(x, 0, z)
    cc.run = Input.ActionDown("run")
    if Input.ActionPressed("jump") and not UI.visible(UI.find("Options")) then cc.jump = true end   -- only works on the ground

    if w:position(self.entity).y < self.fall_limit then
        w:set_position(self.entity, self.spawn)
        cc.vertical_speed = 0
        Game.say("Fell off the world: back to the start")
    end
end

return Player
