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

local function set_mouse(e, mode)                  -- 0 Stop, 1 Pass, 2 Ignore
    world:get(e, "Control").mouse = mode
end

local function utf8_prefix(text, n)                -- the first n characters
    if n >= utf8.len(text) then return text end
    return text:sub(1, utf8.offset(text, n + 1) - 1)
end

-- ---------- Tooltip ----------

-- Widgets.tooltip(canvas) -> { show(text, rect), hide() }: one small label panel, shared. It sits just right of the
-- rect it is given (the hovered element's UI.rect).
function Widgets.tooltip(canvas)
    Widgets.canvas = Widgets.canvas or canvas
    local panel = UI.create("Panel", "Tooltip", canvas)
    set_mouse(panel, 2)                            -- never takes the mouse, so hovering does not flicker
    local label = UI.create("Label", "Text", panel)
    fill_parent(label)
    set_mouse(label, 2)
    UI.hide(panel)
    local t = { panel = panel, shown = false }
    local function at_mouse()
        local mx, my = UI.mouse(panel)
        if mx then
            local c = ctl(panel)
            local w = c.offset_right - c.offset_left
            place(panel, mx + 16, my + 18, w, 28)
        end
    end
    -- show(text [, rect]): next to the mouse and following it; with a rect (UI.rect of an element): beside that instead
    function t.show(text, r)
        UI.set_text(label, text)
        local w = math.max(80, #text * 8 + 16)
        place(panel, 0, 0, w, 28)
        t.shown, t.fixed = true, r
        if r then place(panel, r.x + r.w + 4, r.y, w, 28) else at_mouse() end
        UI.show(panel)
    end
    function t.hide() t.shown = false; UI.hide(panel) end
    Events.on("frame", function() if t.shown and not t.fixed then at_mouse() end end, panel)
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

local slot_of = {}                                 -- slot button entity -> { grid, index }
local drag = nil                                   -- { grid, slot, ghost, x, y } while a stack is being dragged
local suppress_click = false                       -- a drag ended this frame: its release is not a click
local was_down = false

local function ghost_for(grid)
    local parent = Widgets.canvas or grid.root
    local g = UI.create("Panel", "DragGhost", parent)
    set_mouse(g, 2)
    local l = UI.create("Label", "Text", g)
    fill_parent(l)
    set_mouse(l, 2)
    return g, l
end

local function drop_target()                       -- the slot button under the mouse, or nil
    local e = UI.pick()
    while e do
        if slot_of[e] then return slot_of[e] end
        local ok, h = pcall(function() return world:get(e, "Hierarchy").parent end)
        e = ok and h or nil
    end
end

Events.on("frame", function()
    suppress_click = false                         -- lives for one frame: this frame's release (UI events come after)
    local down = UI.mouse_down()
    if down and not was_down then                  -- a press: maybe the start of a drag
        local t = drop_target()
        if t and t.grid.inv:get(t.index) and not t.grid.no_drag then
            local mx, my = UI.mouse(t.grid.root)
            drag = { grid = t.grid, slot = t.index, mx = mx, my = my, active = false }
        end
    elseif down and drag then
        local mx, my = UI.mouse(drag.grid.root)
        if not drag.active and mx and (math.abs(mx - drag.mx) > 6 or math.abs(my - drag.my) > 6) then
            drag.active = true
            drag.ghost, drag.label = ghost_for(drag.grid)
            local s = drag.grid.inv:get(drag.slot)
            UI.set_text(drag.label, item_name(s.item) .. (s.n > 1 and (" x" .. s.n) or ""))
            Widgets.held = nil
        end
        if drag.active then
            local gx, gy = UI.mouse(drag.ghost)
            if gx then place(drag.ghost, gx - 24, gy - 14, 110, 28) end
        end
    elseif not down and was_down and drag then      -- released
        if drag.active then
            local t = drop_target()
            if t then Inventory.transfer(drag.grid.inv, drag.slot, t.grid.inv, t.index) end
            Events.emit("slot.dropped", drag.grid, drag.slot, t and t.grid, t and t.index)
            world:destroy(drag.ghost)
            Events.emit("inventory.changed", drag.grid.inv)
            if t then Events.emit("inventory.changed", t.grid.inv) end
            suppress_click = true                  -- the release is not also a click on the slot
        end
        drag = nil
    end
    was_down = down
end)

-- Widgets.item_grid(parent, inv, { x, y, columns = 5, size = 48, gap = 4, tooltip = tip, no_drag = false }) -> grid
-- A button per slot: the item's icon (its "icon" path) with the count, or its name and count when it has none.
-- Drag a stack from one slot to another (of any grid), or click a slot and then another. Emits "slot.clicked"
-- (grid, slot) and "slot.dropped" (grid, slot, to_grid, to_slot); set grid.on_click = function(grid, slot) to react
-- to a click yourself (the shop screen sells with it).
function Widgets.item_grid(parent, inv, opts)
    opts = opts or {}
    local cols, size, gap = opts.columns or 5, opts.size or 48, opts.gap or 4
    local root = UI.create("Control", "ItemGrid", parent)
    local rows = math.ceil(inv.size / cols)
    place(root, opts.x or 0, opts.y or 0, cols * (size + gap), rows * (size + gap))
    local grid = { root = root, inv = inv, buttons = {}, icons = {}, counts = {}, tooltip = opts.tooltip, no_drag = opts.no_drag }

    local function refresh()
        for i, b in ipairs(grid.buttons) do
            local s = inv:get(i)
            local mark = (Widgets.held and Widgets.held.inv == inv and Widgets.held.slot == i) and "*" or ""
            local d = s and Content.get("item", s.item)
            local icon = d and d.icon
            local img = world:get(grid.icons[i], "Image")
            if icon and icon ~= "" then                -- the count goes on a label over the icon (the icon covers the button's text)
                img.path = icon
                UI.show(grid.icons[i])
                UI.set_text(b, "")
                UI.set_text(grid.counts[i], mark .. (s.n > 1 and ("x" .. s.n) or ""))
            else
                UI.hide(grid.icons[i])
                UI.set_text(grid.counts[i], "")
                UI.set_text(b, s and (mark .. item_name(s.item) .. (s.n > 1 and (" x" .. s.n) or "")) or mark)
            end
        end
    end
    grid.refresh = refresh

    for i = 1, inv.size do
        local b = UI.create("Button", "Slot" .. i, root)
        local col, row = (i - 1) % cols, (i - 1) // cols
        place(b, col * (size + gap), row * (size + gap), size, size)
        grid.buttons[i] = b
        slot_of[b] = { grid = grid, index = i }
        local icon = UI.create("Image", "Icon", b)
        fill_parent(icon)
        set_mouse(icon, 2)
        UI.hide(icon)
        grid.icons[i] = icon
        local count = UI.create("Label", "Count", b)     -- after the icon, so drawn over it
        fill_parent(count)
        set_mouse(count, 2)
        local cl = world:get(count, "Label")
        cl.align, cl.valign, cl.shadow = "Right", "Bottom", true
        grid.counts[i] = count
        UI.connect(b, "pressed", function()
            if suppress_click then suppress_click = false; return end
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
            if grid.tooltip and s and not (drag and drag.active) then
                local d = Content.get("item", s.item)
                local text = item_name(s.item)
                if d and d.description then text = text .. ": " .. d.description end
                grid.tooltip.show(text)
            end
        end)
        UI.connect(b, "mouse_exited", function() if grid.tooltip then grid.tooltip.hide() end end)
    end

    Events.on("inventory.changed", function(changed) if changed == inv then refresh() end end, root)
    refresh()
    return grid
end

-- ---------- Scroll list ----------

-- Widgets.scroll_list(parent, x, y, w, h [, row_h = 30]) -> list: rows of buttons in a clipped area that the mouse wheel
-- scrolls. list:add(text, on_press) -> button     list:clear()     list:scroll_to(row)     list.root, list.content
function Widgets.scroll_list(parent, x, y, w, h, row_h)
    row_h = row_h or 30
    local root = UI.create("Control", "ScrollList", parent)
    place(root, x, y, w, h)
    world:get(root, "Control").clip = true
    local content = UI.create("Control", "Content", root)
    place(content, 0, 0, w, h)
    local list = { root = root, content = content, rows = {}, offset = 0, w = w, h = h, row_h = row_h, x = x, y = y }

    local function apply()
        local max = math.max(0, #list.rows * row_h - h)
        list.offset = math.max(0, math.min(list.offset, max))
        place(content, 0, -list.offset, w, math.max(h, #list.rows * row_h))
    end
    function list:add(text, on_press)
        local b = UI.create("Button", "Row" .. (#self.rows + 1), content)
        place(b, 0, #self.rows * row_h, w - 2, row_h - 2)
        UI.set_text(b, text)
        local row = #self.rows + 1
        if on_press then UI.connect(b, "pressed", function() on_press(b, row) end) end
        self.rows[row] = b
        apply()
        return b
    end
    function list:clear()
        for _, b in ipairs(self.rows) do world:destroy(b) end
        self.rows, self.offset = {}, 0
        apply()
    end
    function list:scroll_to(row) self.offset = (row - 1) * row_h; apply() end
    Events.on("frame", function()
        local wheel = UI.wheel()
        if wheel ~= 0 and UI.visible(root) then
            local mx, my = UI.mouse(root)
            if mx and mx >= x and mx < x + w and my >= y and my < y + h then
                list.offset = list.offset - wheel * row_h
                apply()
            end
        end
    end, root)
    return list
end

-- ---------- Dialogue box ----------

-- Widgets.dialogue_box(parent [, { height, max_choices, speed = 40 }]) -> box. box:show(runner) displays a Dialogue
-- runner: the speaker, the text typed out at speed characters a second (0: all at once; a click on the text completes
-- it), then one button per choice (a click on the text moves on when there are none). It hides itself when the
-- conversation ends.
function Widgets.dialogue_box(parent, opts)
    opts = opts or {}
    Widgets.canvas = Widgets.canvas or parent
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
    local box                                          -- this box (below); its choice buttons answer its own runner
    for i = 1, max_choices do
        local b = UI.create("Button", "Choice" .. i, root)
        place(b, 16, 110 + (i - 1) * 30, 700, 26)
        UI.hide(b)
        choices[i] = b
        UI.connect(b, "pressed", function()
            if box and box.runner then box.runner:choose(i) end
        end)
    end
    UI.hide(root)

    box = { root = root, speaker = speaker, text = text, choices = choices, speed = opts.speed or 40, typed = 0 }
    Widgets.box = box

    local function show_choices(r)
        for i, b in ipairs(choices) do
            local ch = r.choices[i]
            if ch then UI.set_text(b, i .. ". " .. ch.text); UI.show(b) else UI.hide(b) end
        end
    end
    local function hide_choices() for _, b in ipairs(choices) do UI.hide(b) end end
    local function typing(r) return box.speed > 0 and box.typed < (utf8.len(r.text or "") or 0) end

    UI.connect(text, "pressed", function()
        local r = box.runner
        if not r then return end
        if typing(r) then box.typed = utf8.len(r.text); UI.set_text(text, r.text); show_choices(r)
        else r:advance() end
    end)

    local function render(r)
        if r ~= box.runner then return end
        UI.set_text(speaker, r.speaker or "")
        box.typed = box.speed > 0 and 0 or utf8.len(r.text or "")
        box.acc = 0
        UI.set_text(text, box.speed > 0 and "" or (r.text or ""))
        if box.speed > 0 then hide_choices() else show_choices(r) end
    end
    Events.on("dialogue.node", render, root)
    Events.on("dialogue.ended", function(r)
        if r == box.runner then box.runner = nil; UI.hide(root) end
    end, root)
    Events.on("frame", function(dt)
        local r = box.runner
        if r and typing(r) then
            box.acc = (box.acc or 0) + dt * box.speed
            local n = math.floor(box.acc)
            if n > 0 then
                box.acc = box.acc - n
                box.typed = math.min(box.typed + n, utf8.len(r.text))
                UI.set_text(text, utf8_prefix(r.text, box.typed))
                if not typing(r) then show_choices(r) end
            end
        end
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
    Widgets.canvas = Widgets.canvas or parent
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
