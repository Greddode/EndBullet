-- Widgets: ready-made game UI over the UI table: a window, an item grid (inventory), a tooltip, a dialogue box and a
-- shop screen. They only build entities and call Inventory / Dialogue / Shop; change the look by editing the entities
-- they return (world:get(e, "Control") ...). Run once at game start (content.c). Documented in game_runtime.h.

local Widgets = { held = nil }
_G.Widgets = Widgets

local function ctl(e) return world:get(e, "Control") end

local function place(e, x, y, w, h)               -- top-left anchored, x y w h in canvas units
    local c = ctl(e)
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0, 0, 0, 0
    c.offset_left, c.offset_top, c.offset_right, c.offset_bottom = x, y, x + w, y + h
end

local function fill_parent(e)
    local c = ctl(e)
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0, 0, 1, 1
    c.offset_left, c.offset_top, c.offset_right, c.offset_bottom = 0, 0, 0, 0
end

local function item_name(item)
    local d = Content.get("item", item)
    return d and d.name or item
end

-- ---------- Tooltip ----------

-- Widgets.tooltip(canvas) -> { show(text, rect), hide() }: one small label panel, shared. It sits just right of the
-- rect it is given (the hovered element's UI.rect).
function Widgets.tooltip(canvas)
    local panel = UI.create("Panel", "Tooltip", canvas)
    local label = UI.create("Label", "Text", panel)
    fill_parent(label)
    UI.hide(panel)
    local t = {}
    function t.show(text, r)
        UI.set_text(label, text)
        local w = math.max(80, #text * 8 + 16)
        place(panel, r.x + r.w + 4, r.y, w, 28)
        UI.show(panel)
    end
    function t.hide() UI.hide(panel) end
    t.panel = panel
    return t
end

-- ---------- Window ----------

-- Widgets.window(parent, title, x, y, w, h) -> { root, body, close }: a panel with a title and a close button
-- (close hides it and emits "window.closed" with the root). Put your own elements under .body.
function Widgets.window(parent, title, x, y, w, h)
    local root = UI.create("Panel", title, parent)
    place(root, x, y, w, h)
    local head = UI.create("Label", "Title", root)
    place(head, 12, 6, w - 60, 24)
    UI.set_text(head, title)
    local close = UI.create("Button", "Close", root)
    place(close, w - 34, 6, 28, 24)
    UI.set_text(close, "x")
    UI.connect(close, "pressed", function()
        UI.hide(root)
        Events.emit("window.closed", root)
    end)
    local body = UI.create("Control", "Body", root)
    place(body, 8, 36, w - 16, h - 44)
    return { root = root, body = body, close = close, title = head }
end

-- ---------- Item grid ----------

-- Widgets.item_grid(parent, inv, { x, y, columns = 5, size = 48, gap = 4, tooltip = tip }) -> grid
-- A button per slot, text "Name x3". Click a slot to pick its stack up (grid.selected), click another slot (of any
-- grid) to move it there: onto an empty slot, onto the same item, or swapping places. Emits "slot.clicked" (grid, slot)
-- first; set grid.on_click = function(grid, slot) to react (the shop uses that to sell).
function Widgets.item_grid(parent, inv, opts)
    opts = opts or {}
    local cols, size, gap = opts.columns or 5, opts.size or 48, opts.gap or 4
    local root = UI.create("Control", "ItemGrid", parent)
    local rows = math.ceil(inv.size / cols)
    place(root, opts.x or 0, opts.y or 0, cols * (size + gap), rows * (size + gap))
    local grid = { root = root, inv = inv, buttons = {}, tooltip = opts.tooltip }

    local function refresh()
        for i, b in ipairs(grid.buttons) do
            local s = inv:get(i)
            local mark = (Widgets.held and Widgets.held.inv == inv and Widgets.held.slot == i) and "*" or ""
            if s then
                UI.set_text(b, mark .. item_name(s.item) .. (s.n > 1 and (" x" .. s.n) or ""))
            else
                UI.set_text(b, mark)
            end
        end
    end
    grid.refresh = refresh

    for i = 1, inv.size do
        local b = UI.create("Button", "Slot" .. i, root)
        local col, row = (i - 1) % cols, (i - 1) // cols
        place(b, col * (size + gap), row * (size + gap), size, size)
        grid.buttons[i] = b
        UI.connect(b, "pressed", function()
            Events.emit("slot.clicked", grid, i)
            if grid.on_click then return grid.on_click(grid, i) end
            local h = Widgets.held
            if not h then
                if inv:get(i) then Widgets.held = { inv = inv, slot = i } end
            else
                Widgets.held = nil
                Inventory.transfer(h.inv, h.slot, inv, i)
            end
            Events.emit("inventory.changed", inv)
            if h then Events.emit("inventory.changed", h.inv) end
        end)
        UI.connect(b, "mouse_entered", function()
            local s = inv:get(i)
            if grid.tooltip and s then
                local d = Content.get("item", s.item)
                local text = item_name(s.item)
                if d and d.description then text = text .. ": " .. d.description end
                grid.tooltip.show(text, UI.rect(b))
            end
        end)
        UI.connect(b, "mouse_exited", function() if grid.tooltip then grid.tooltip.hide() end end)
    end

    Events.on("inventory.changed", function(changed) if changed == inv then refresh() end end, root)
    refresh()
    return grid
end

-- ---------- Dialogue box ----------

-- Widgets.dialogue_box(parent) -> box. box:show(runner) displays a Dialogue runner (speaker, text, one button per
-- choice; a click on the text moves on when there are no choices) and hides itself when the conversation ends.
function Widgets.dialogue_box(parent, opts)
    opts = opts or {}
    local max_choices = opts.max_choices or 6
    local root = UI.create("Panel", "DialogueBox", parent)
    local c = ctl(root)                                -- along the bottom of the screen
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0.1, 1, 0.9, 1
    c.offset_left, c.offset_right, c.offset_top, c.offset_bottom = 0, 0, -(opts.height or 220), -16
    local speaker = UI.create("Label", "Speaker", root)
    place(speaker, 16, 8, 400, 24)
    local text = UI.create("Button", "Text", root)     -- a button so a click can advance
    place(text, 16, 36, 700, 70)
    local choices = {}
    for i = 1, max_choices do
        local b = UI.create("Button", "Choice" .. i, root)
        place(b, 16, 110 + (i - 1) * 30, 700, 26)
        UI.hide(b)
        choices[i] = b
        UI.connect(b, "pressed", function()
            if Widgets.box and Widgets.box.runner then Widgets.box.runner:choose(i) end
        end)
    end
    UI.connect(text, "pressed", function()
        if Widgets.box and Widgets.box.runner then Widgets.box.runner:advance() end
    end)
    UI.hide(root)

    local box = { root = root, speaker = speaker, text = text, choices = choices }
    Widgets.box = box

    local function render(r)
        if r ~= box.runner then return end
        UI.set_text(speaker, r.speaker or "")
        UI.set_text(text, r.text or "")
        for i, b in ipairs(choices) do
            local ch = r.choices[i]
            if ch then UI.set_text(b, i .. ". " .. ch.text); UI.show(b) else UI.hide(b) end
        end
    end
    Events.on("dialogue.node", render, root)
    Events.on("dialogue.ended", function(r)
        if r == box.runner then box.runner = nil; UI.hide(root) end
    end, root)

    function box:show(runner)
        box.runner = runner
        UI.show(root)
        if runner.done then box.runner = nil; UI.hide(root) else render(runner) end
    end
    return box
end

-- ---------- Shop screen ----------

-- Widgets.shop_screen(parent, shop, inv [, tooltip]) -> screen: a window with the shop's stock (click to buy one),
-- the player's grid (click a slot to sell one), the money and a message line. Emits "shop.refused" (shop, why).
function Widgets.shop_screen(parent, shop, inv, tooltip)
    local win = Widgets.window(parent, "Shop", 100, 60, 640, 420)
    local money = UI.create("Label", "Money", win.body)
    place(money, 0, 0, 300, 24)
    local msg = UI.create("Label", "Message", win.body)
    place(msg, 0, 340, 600, 24)
    local screen = { window = win, money = money, message = msg, buttons = {} }

    local function refresh()
        UI.set_text(money, "Gold: " .. inv.money)
        for i, e in ipairs(shop.stock) do
            local b = screen.buttons[i]
            local left = e.qty and (" (" .. e.qty .. " left)") or ""
            UI.set_text(b, item_name(e.item) .. "  " .. (shop:price(e.item) or "?") .. "g" .. left)
        end
    end
    screen.refresh = refresh

    for i, e in ipairs(shop.stock) do
        local b = UI.create("Button", "Stock" .. i, win.body)
        place(b, 0, 30 + (i - 1) * 32, 280, 28)
        screen.buttons[i] = b
        UI.connect(b, "pressed", function()
            local ok, why = shop:buy(inv, e.item)
            UI.set_text(msg, ok and ("Bought " .. item_name(e.item)) or ("Cannot buy: " .. why))
            if not ok then Events.emit("shop.refused", shop, why) end
            refresh()
        end)
    end

    local grid = Widgets.item_grid(win.body, inv, { x = 310, y = 30, columns = 5, size = 48, tooltip = tooltip })
    grid.on_click = function(g, slot)
        local s = inv:get(slot)
        if not s then return end
        local name = item_name(s.item)
        local ok, why = shop:sell(inv, slot)
        UI.set_text(msg, ok and ("Sold " .. name) or ("Cannot sell: " .. why))
        if not ok then Events.emit("shop.refused", shop, why) end
        refresh()
    end
    screen.grid = grid
    Events.on("shop.bought", refresh, win.root)
    Events.on("shop.sold", refresh, win.root)
    refresh()
    return screen
end

return true
