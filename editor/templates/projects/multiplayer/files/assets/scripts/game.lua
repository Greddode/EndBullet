-- The rules of @NAME@. The same script runs on every machine: the HOST decides, and what it
-- places or sets reaches everyone. Playing alone, you are the host of a game with one player,
-- so nothing here asks whether there is a network at all.
-- Put this script on one entity of the scene ("Game").

local Rules = {}

local THROWS_A_SECOND = 4
local colors = {            -- by player number, from 0
    { 90, 160, 250 }, { 250, 120, 80 }, { 120, 210, 110 }, { 240, 210, 90 },
    { 190, 120, 230 }, { 90, 220, 220 }, { 240, 140, 190 }, { 200, 200, 200 },
}
local last_throw = {}       -- player -> when

local function player_entity(player)
    for e in world:each("NetworkEntity", "CharacterController") do
        if Network.Owner(e) == player then return e end
    end
end

-- Host: a character for a player, theirs to move (the prefab's NetworkEntity has owner_moves on)
local function add_player(player)
    local angle = player * math.pi / 4
    local at = vector3(256 + 4 * math.sin(angle), 0.1, 256 + 4 * math.cos(angle))
    Network.Spawn("assets/prefabs/player.prefab", at, { owner = player, values = { color = colors[player % #colors + 1] } })
    Network.Set(nil, "score " .. player, 0)
end

-- Anyone can send anything: the host checks what it is asked
local function throw(player, x, y, z)
    if type(x) ~= "number" or type(y) ~= "number" or type(z) ~= "number" then return end
    local length = math.sqrt(x * x + y * y + z * z)
    local from = player_entity(player)
    if not from or not (length > 0.01 and length < 100) then return end
    local now = Network.Time()
    if last_throw[player] and now - last_throw[player] < 1 / THROWS_A_SECOND then return end
    last_throw[player] = now

    x, y, z = x / length, y / length, z / length
    local p = world:position(from)
    local ball = Network.Spawn("assets/prefabs/ball.prefab", vector3(p.x + x, p.y + 1.5 + y, p.z + z))
    world:get(ball, "RigidBody").velocity = vector3(x * 14, y * 14 + 3, z * 14)
end

function Rules.start(self)
    Network.On("throw", throw)
    self.handlers = {
        joined = Events.on("network.joined", function(player) if Network.IsHost() then add_player(player) end end),
        -- Back to playing alone: the host took its entities along, ours too
        gone = Events.on("network.disconnected", function() if not Network.IsDedicated() and not player_entity(0) then add_player(0) end end),
    }
    -- A dedicated server (ebplayer --server) has no one at its keyboard, so it gets no character
    if Network.IsHost() and not Network.IsDedicated() then add_player(0) end
end

return Rules
