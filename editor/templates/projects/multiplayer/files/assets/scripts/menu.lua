-- The menu (F1): host a game, find one on the local network, or join one by its address; and
-- the list of players with their scores. It sits on the UI entity "Menu" and builds its rows
-- from code.

local M = {}
Menu = {}               -- for the other scripts: Menu.open()

local PORT = 7777
local world
local found = {}        -- the games Network.Search found

function Menu.open() return UI.visible(M.panel) end

local function show(on)
    UI.show(M.panel, on)
    Input.SetMouseLocked(not on)
end

local function say(text) UI.set_text(M.status, text) end

local function make(kind, name, x, y, width, text)
    local e = UI.create(kind, name, M.panel)
    local c = world:get(e, "Control")
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0, 0, 0, 0
    c.offset_left, c.offset_top, c.offset_right, c.offset_bottom = x, y, x + width, y + 34
    if text then UI.set_text(e, text) end
    return e
end

local function use_name()
    local name = UI.text(M.name)
    if name ~= "" then Network.SetPlayerName(name) end
end

local function host()
    use_name()
    if Network.Host(PORT, 8) then say("Hosting. Others join this computer's address."); show(false) else say("Could not host: is another game hosting on this computer?") end
end

local function join(address)
    use_name()
    local name, port = address:match("^%s*(.-):(%d+)%s*$")
    if Network.Join(name or address, tonumber(port) or PORT) then say("Joining " .. address .. "...") end
end

local function search()
    found = {}
    for _, b in ipairs(M.found) do UI.hide(b) end
    say("Looking for games on this network...")
    Network.Search(PORT)
end

local function on_found(game)
    if #found == #M.found then return end
    found[#found + 1] = game
    local b = M.found[#found]
    UI.set_text(b, ("%s   %d / %d"):format(game.title, game.players, game.max_players))
    UI.show(b)
    say("Pick a game to join it.")
end

function M.start(self)
    world, M.panel = self.world, self.entity
    make("Label", "Title", 24, 14, 400, "@NAME@")
    make("Label", "Name label", 24, 62, 110, "Your name")
    M.name = make("TextBox", "Name", 140, 60, 280, Network.PlayerName(Network.LocalPlayer()))
    UI.connect(make("Button", "Host", 24, 110, 396, "Host a game"), "pressed", host)
    M.address = make("TextBox", "Address", 24, 158, 280, "127.0.0.1")
    UI.connect(make("Button", "Join", 314, 158, 106, "Join"), "pressed", function() join(UI.text(M.address)) end)
    UI.connect(make("Button", "Search", 24, 206, 396, "Find games on this network"), "pressed", search)
    M.found = {}
    for i = 1, 3 do
        local b = make("Button", "Found " .. i, 44, 204 + 42 * i, 356)
        UI.connect(b, "pressed", function() join(found[i].address .. ":" .. found[i].port) end)
        UI.hide(b)
        M.found[i] = b
    end
    UI.connect(make("Button", "Leave", 24, 380, 190, "Leave the game"), "pressed", function() say("Playing alone."); Network.Leave() end)
    UI.connect(make("Button", "Close", 230, 380, 190, "Play (F1)"), "pressed", function() show(false) end)
    M.status = make("Label", "Status", 24, 424, 396, "Playing alone.")

    Events.on("network.found", on_found)
    Events.on("network.connected", function() say("Joined."); show(false) end)
    Events.on("network.disconnected", function(reason) say(reason); show(true) end)
    -- The editor may have made this a game of several players already (Players in the Game panel)
    show(Network.Status() == "offline")
end

function M.update(self, dt)
    if Input.KeyPressed(Key.F1) then show(not Menu.open()) end
    local lines = {}
    for _, p in ipairs(Network.Players()) do
        local ping = p.ping > 0 and ("   %.0f ms"):format(p.ping) or ""
        lines[#lines + 1] = ("%s: %d%s"):format(p.name, Network.Get(nil, "score " .. p.id, 0), ping)
    end
    UI.set_text(UI.find("UI/Players"), table.concat(lines, "\n"))
end

return M
