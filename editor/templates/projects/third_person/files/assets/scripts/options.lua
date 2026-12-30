-- The options menu of @NAME@: F1 or pad Start. It sits on the UI entity "Options" and builds
-- its rows from code. The engine keeps what the player picks here (controls.cfg, audio.cfg).

local Options = {}
local world          -- set in start

local function put(e, x, y, width, height)          -- place a widget inside the panel
    local c = world:get(e, "Control")
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0, 0, 0, 0
    c.offset_left, c.offset_top, c.offset_right, c.offset_bottom = x, y, x + width, y + height
end

local function make(self, kind, name, x, y, width, text)
    local e = UI.create(kind, name, self.entity)
    put(e, x, y, width, 32)
    if text then UI.set_text(e, text) end
    return e
end

local function checkbox(self, y, text, get, set)
    local e = make(self, "CheckBox", text, 24, y, 340, text)
    self.world:get(e, "CheckBox").checked = get()
    UI.connect(e, "toggled", function(_, on) set(on) end)
    self.refresh[#self.refresh + 1] = function() self.world:get(e, "CheckBox").checked = get() end
end

local function slider(self, y, text, low, high, get, set)
    make(self, "Label", text .. " label", 24, y, 190, text)
    local e = make(self, "Slider", text, 220, y, 144)
    local s = self.world:get(e, "Slider")
    s.min, s.max, s.step, s.value = low, high, (high - low) / 20, get()
    UI.connect(e, "value_changed", function(_, value) set(value) end)
    self.refresh[#self.refresh + 1] = function() self.world:get(e, "Slider").value = get() end
end

local actions = {
    { "move_forward", "Forward" }, { "move_back", "Back" }, { "move_left", "Left" },
    { "move_right", "Right" }, { "run", "Run" }, { "jump", "Jump" },
}
local slots = { 0, 2 }          -- the first keyboard key and the gamepad binding

local function build(self)
    self.refresh, self.buttons = {}, {}
    make(self, "Label", "Title", 24, 12, 300, "Options   (F1 closes)")
    slider(self, 60, "Text size", 0.75, 1.75, Accessibility.TextScale, Accessibility.SetTextScale)
    checkbox(self, 100, "High contrast", Accessibility.HighContrast, Accessibility.SetHighContrast)
    checkbox(self, 140, "Reduce motion", Accessibility.ReduceMotion, Accessibility.SetReduceMotion)
    slider(self, 180, "Look sensitivity", 0.2, 3, Input.LookSensitivity, Input.SetLookSensitivity)
    checkbox(self, 220, "Invert look", Input.LookInvertY, Input.SetLookInvertY)
    checkbox(self, 260, "Press once to run", function() return Input.Toggle("run") end,
             function(on) Input.SetToggle("run", on) end)
    slider(self, 300, "Volume", 0, 1, function() return Audio.BusVolume("master") end,
           function(v) Audio.SetBusVolume("master", v) end)

    local levels = { "Low", "Medium", "High", "Ultra" }
    make(self, "Label", "Graphics label", 24, 340, 190, "Graphics")
    self.graphics = make(self, "Button", "Graphics", 220, 340, 144)
    UI.connect(self.graphics, "pressed", function()          -- each press: the next level
        local at = 0
        for i, name in ipairs(levels) do if name == Quality.Level() then at = i end end
        Quality.SetLevel(levels[at % #levels + 1])
        for _, refresh in ipairs(self.refresh) do refresh() end
    end)
    slider(self, 380, "3D resolution", 0.25, 1, function() return Quality.Get("render_scale") end,
           function(v) Quality.Set("render_scale", v) end)

    make(self, "Label", "Keys", 540, 24, 130, "Key")
    make(self, "Label", "Pad", 690, 24, 140, "Gamepad")
    for row, action in ipairs(actions) do
        local y = 20 + row * 40
        make(self, "Label", action[2] .. " label", 410, y, 120, action[2])
        for column, slot in ipairs(slots) do
            local e = make(self, "Button", action[2] .. slot, column == 1 and 540 or 690, y, 140)
            UI.connect(e, "pressed", function() Input.StartRebind(action[1], slot) end)
            self.buttons[#self.buttons + 1] = { e = e, action = action[1], slot = slot }
        end
    end
    local hint = make(self, "Label", "Hint", 410, 300, 420, "Pick one, then press the new key. Esc cancels.")
    self.world:get(hint, "Label").wrap = true

    local reset = make(self, "Button", "Reset", 24, 440, 200, "Reset to defaults")
    UI.connect(reset, "pressed", function()
        Input.ResetBindings()
        Accessibility.Reset()
        Audio.ResetBuses()
        Quality.Reset()
        for _, refresh in ipairs(self.refresh) do refresh() end
    end)
end

local function open(self, on)
    UI.show(self.entity, on)
    Input.SetMouseLocked(not on)
    if not on then Input.CancelRebind() end
end

function Options.start(self)
    world = self.world
    Input.AddAction("menu", Key.F1, 0, Bind.PAD_START)
    self.world:get(UI.find("UI"), "Canvas").navigate = true    -- arrows / d-pad move, Enter / pad A press
    build(self)
end

function Options.update(self, dt)
    if Input.ActionPressed("menu") then open(self, not UI.visible(self.entity)) end
    if not UI.visible(self.entity) then return end
    UI.set_text(self.graphics, Quality.Level())
    for _, b in ipairs(self.buttons) do
        UI.set_text(b.e, Input.CodeName(Input.Binding(b.action, b.slot)))
    end
end

return Options
