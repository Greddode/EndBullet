-- The coin counter at the top right and the message in the middle of the screen. They are UI
-- entities (UI/HUD/Rows/Coins, UI/HUD/Rows/Progress, UI/Message) made in the UI workspace
-- (Ctrl+F4): change how they look there, and what they say here. Other scripts call
--   Game.coin_collected()  and  Game.say("text")
-- Put this script on the "UI/HUD" entity.

local Hud = {}

Game = { coins = 0, total = 0, message_time = 0 }

local function refresh()
    local w = Hud.world
    UI.set_text(UI.find("UI/HUD/Rows/Coins"), "Coins: " .. Game.coins .. " / " .. Game.total)
    local bar = w:get(UI.find("UI/HUD/Rows/Progress"), "ProgressBar")
    bar.max = math.max(Game.total, 1)
    bar.value = Game.coins
end

function Game.coin_collected()
    Game.coins = Game.coins + 1
    refresh()
    if Game.coins == Game.total then Game.say("All coins found!", 4) end
end

function Game.say(text, seconds)
    local m = UI.find("UI/Message")
    UI.set_text(m, text)
    UI.show(m)
    Game.message_time = seconds or 2
end

function Hud.start(self)
    Hud.world = self.world
    Game.coins, Game.total, Game.message_time = 0, 0, 0
    for e in self.world:each("Script") do          -- every coin is an entity running pickup.lua
        local s = self.world:get(e, "Script")
        if s.path:find("pickup.lua", 1, true) then Game.total = Game.total + 1 end
    end
    refresh()
end

function Hud.update(self, dt)
    if Game.message_time > 0 then
        Game.message_time = Game.message_time - dt
        if Game.message_time <= 0 then UI.hide(UI.find("UI/Message")) end
    end
end

return Hud
