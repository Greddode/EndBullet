-- Selection, Orders and Placement: picking units, giving them orders and putting buildings on a grid, for overhead games
-- (the camera, fog, minimap and game speed are in C: strategy.h). Run once at game start (content.c). Documented in
-- docs/strategy.md and engine/api/strategy.api.

local Strategy = _G.Strategy or {}
_G.Strategy = Strategy

local function plain(v) return { x = v.x, y = v.y, z = v.z } end
local function real_time() return GameSpeed.RealTime() end
local function alive(e) return e ~= nil and world:alive(e) end
local function dist2(a, b) local dx, dz = a.x - b.x, a.z - b.z; return dx * dx + dz * dz end
-- While Placement shows a preview the mouse buttons are its own: a click that places or cancels is not also a selection or an order
local placed_frame = false
local function placing() return placed_frame or Placement.active() ~= nil end
local function as_list(units)
    if units == nil then return {} end
    if type(units) == "number" then return { units } end
    return units
end

-- ---------- Ground markers: selection rings, placement frames, order targets ----------
-- Terrain decals are one list of up to 64, so every part adds to it here and it is set once a frame.

local providers = {}
function Strategy.add_markers(name, fn) providers[name] = fn end
function Strategy.remove_markers(name) providers[name] = nil end

local last_count = 0
local function draw_markers()
    local list = {}
    local function add(x, z, hx, hz, angle, shape, col, thickness)
        if #list < 64 then list[#list + 1] = { x, z, hx, hz, angle or 0, shape, col, thickness or 0.15 } end
    end
    local names = {}
    for name in pairs(providers) do names[#names + 1] = name end
    table.sort(names)
    for _, name in ipairs(names) do providers[name](add) end
    if #list == 0 and last_count == 0 then return end
    pcall(function()                                    -- no terrain, no markers
        if #list < last_count then Terrain.ClearDecals() end
        for i, d in ipairs(list) do Terrain.SetDecal(i - 1, { x = d[1], y = d[2] }, { x = d[3], y = d[4] }, d[5], d[6], d[7], d[8]) end
    end)
    last_count = #list
end

-- The level is about to be left (content.lua): its ground may come back later, without what is marked now
function Strategy._level_leave()
    if last_count > 0 then pcall(Terrain.ClearDecals) end
    last_count = 0
end

-- ---------- Selection ----------

local Selection = {}
_G.Selection = Selection

local sel_cfg = { team = 0, enabled = false, click_pixels = 14, drag_pixels = 6, double_click = 0.4, rings = true,
                  ring_color = { r = 90, g = 255, b = 120, a = 230 }, groups = true }
local chosen, chosen_set = {}, {}
local groups = {}
local drag = nil
local last_click = { time = -10, entity = nil }
local last_group = { n = 0, time = -10 }
local box_entity = nil

local function changed() Events.emit("selection.changed", chosen) end

local function selectable(e)
    return alive(e) and world:has(e, "Selectable")
end

local function mine(e)
    local s = world:get(e, "Selectable")
    return s and (sel_cfg.team < 0 or s.team == sel_cfg.team)
end

-- Selection.get() -> the selected entities (a copy)
function Selection.get()
    local out = {}
    for i, e in ipairs(chosen) do out[i] = e end
    return out
end
function Selection.count() return #chosen end
function Selection.contains(e) return chosen_set[e] == true end

local function rebuild(list)
    chosen, chosen_set = {}, {}
    for _, e in ipairs(list) do
        if selectable(e) and not chosen_set[e] then chosen[#chosen + 1] = e; chosen_set[e] = true end
    end
end

function Selection.set(units)
    rebuild(as_list(units))
    changed()
end
function Selection.clear()
    if #chosen == 0 then return end
    chosen, chosen_set = {}, {}
    changed()
end
function Selection.add(units)
    local list = Selection.get()
    for _, e in ipairs(as_list(units)) do list[#list + 1] = e end
    rebuild(list)
    changed()
end
function Selection.remove(units)
    local drop = {}
    for _, e in ipairs(as_list(units)) do drop[e] = true end
    local list = {}
    for _, e in ipairs(chosen) do if not drop[e] then list[#list + 1] = e end end
    rebuild(list)
    changed()
end
function Selection.toggle(e)
    if chosen_set[e] then Selection.remove(e) else Selection.add(e) end
end

-- Selection.type_of(e): what the unit is, as double-click compares: its Selectable.type, else its content id, else its model
function Selection.type_of(e)
    local s = world:get(e, "Selectable")
    if s and s.type ~= "" then return s.type end
    local kind, id = Content.of(e)
    if id then return kind .. ":" .. id end
    local m = world:get(e, "Model")
    return m and m.path or ""
end

-- Selection.unit_at([x, y]) -> the Selectable entity under a point of the view (the mouse by default), or nil
function Selection.unit_at(x, y)
    local e
    if Physics.pick then
        local hit
        if x then hit = Physics.pick(x, y, { models = true }) else hit = Physics.pick({ models = true }) end
        e = hit and hit.entity
    end
    if not e then
        if not x then x, y = UI.mouse_position() end
        if not x then return nil end
        local r = sel_cfg.click_pixels
        local list = UI.entities_in_rect(x - r, y - r, r * 2, r * 2, "Selectable")
        e = list[1]
    end
    while e and not world:has(e, "Selectable") do e = world:parent(e) end
    return e
end

-- Selection.units_in_rect(x0, y0, x1, y1) -> this player's units inside the pixel rectangle
function Selection.units_in_rect(x0, y0, x1, y1)
    local out = {}
    for _, e in ipairs(UI.entities_in_rect(math.min(x0, x1), math.min(y0, y1), math.abs(x1 - x0), math.abs(y1 - y0), "Selectable")) do
        if mine(e) then out[#out + 1] = e end
    end
    return out
end

-- Selection.select_at([x, y], additive): a click. A click on nothing clears (unless additive).
function Selection.select_at(x, y, additive)
    local e = Selection.unit_at(x, y)
    if e and mine(e) then
        if additive then Selection.toggle(e) else Selection.set(e) end
    elseif not additive then
        Selection.clear()
    end
    return e
end

function Selection.select_rect(x0, y0, x1, y1, additive)
    local list = Selection.units_in_rect(x0, y0, x1, y1)
    if additive then Selection.add(list) else Selection.set(list) end
    return list
end

-- Selection.select_same_type(e [, on_screen]): every unit of this player's of the same type as e (on screen by default)
function Selection.select_same_type(e, on_screen, additive)
    local kind = Selection.type_of(e)
    local out = {}
    local candidates
    if on_screen == false then
        candidates = {}
        for u in world:each("Selectable") do candidates[#candidates + 1] = u end
    else
        local w, h = Strategy.ViewSize()
        candidates = UI.entities_in_rect(0, 0, w, h, "Selectable")
    end
    for _, u in ipairs(candidates) do
        if mine(u) and Selection.type_of(u) == kind then out[#out + 1] = u end
    end
    if additive then Selection.add(out) else Selection.set(out) end
    return out
end

-- Control groups: Selection.assign_group(n) / add_to_group(n) / group(n) / recall_group(n [, focus_camera])
function Selection.assign_group(n) groups[n] = Selection.get() end
function Selection.add_to_group(n)
    local g = groups[n] or {}
    for _, e in ipairs(chosen) do g[#g + 1] = e end
    groups[n] = g
end
function Selection.group(n)
    local out = {}
    for _, e in ipairs(groups[n] or {}) do if selectable(e) then out[#out + 1] = e end end
    groups[n] = out
    return out
end
function Selection.center(units)
    local sx, sz, n = 0, 0, 0
    for _, e in ipairs(units or chosen) do
        if alive(e) then local p = world:position(e); sx = sx + p.x; sz = sz + p.z; n = n + 1 end
    end
    if n == 0 then return nil end
    return sx / n, sz / n
end
function Selection.recall_group(n, focus)
    local g = Selection.group(n)
    if #g == 0 then return false end
    Selection.set(g)
    if focus then
        local x, z = Selection.center(g)
        if x then OverheadCamera.LookAt(x, z) end
    end
    return true
end

-- Selection.configure{ team, click_pixels, drag_pixels, double_click, rings, ring_color }
function Selection.configure(opts)
    for k, v in pairs(opts or {}) do sel_cfg[k] = v end
end

-- ---------- the box you drag ----------

local function box_element()
    if box_entity and world:alive(box_entity) then return box_entity end
    local canvas = UI.create("Canvas", "SelectionBox")
    world:get(canvas, "Canvas").layer = 50
    local panel = UI.create("Panel", "Box", canvas)
    local c = world:get(panel, "Control")
    c.mouse = 2
    local p = world:get(panel, "Panel")
    p.color = color(90, 255, 120, 40)
    p.border_color = color(90, 255, 120, 220)
    p.border = 1
    UI.hide(panel)
    box_entity = panel
    return panel
end

local function show_box(x0, y0, x1, y1)
    local panel = box_element()
    local c = world:get(panel, "Control")
    c.anchor_left, c.anchor_top, c.anchor_right, c.anchor_bottom = 0, 0, 0, 0
    c.offset_left, c.offset_top, c.offset_right, c.offset_bottom = math.min(x0, x1), math.min(y0, y1), math.max(x0, x1), math.max(y0, y1)
    UI.show(panel)
end
local function hide_box() if box_entity and world:alive(box_entity) then UI.hide(box_entity) end end

-- ---------- Selection per frame ----------

local function shift_down() return Input.KeyDown(Key.LEFT_SHIFT) or Input.KeyDown(Key.RIGHT_SHIFT) end
local function ctrl_down() return Input.KeyDown(Key.LEFT_CONTROL) or Input.KeyDown(Key.RIGHT_CONTROL) end

local DIGITS = { "1", "2", "3", "4", "5", "6", "7", "8", "9" }

local function selection_input()
    -- Mouse: press, drag, release
    local mx, my = UI.mouse_position()
    if placing() then
        if drag then drag = nil; hide_box() end
    elseif Input.MousePressed(Mouse.LEFT) and mx and not UI.wants_mouse() then
        drag = { x = mx, y = my, active = false }
        drag.cx, drag.cy = UI.mouse(box_element())              -- the same place in canvas units, for the box drawn
    end
    if drag then
        if Input.MouseDown(Mouse.LEFT) then
            if mx then
                if not drag.active and (math.abs(mx - drag.x) > sel_cfg.drag_pixels or math.abs(my - drag.y) > sel_cfg.drag_pixels) then drag.active = true end
                if drag.active and drag.cx then
                    local cx, cy = UI.mouse(box_element())
                    if cx then show_box(drag.cx, drag.cy, cx, cy) end
                end
            end
        else
            local x0, y0, add = drag.x, drag.y, shift_down()
            local x1, y1 = mx or drag.x, my or drag.y
            local was_active = drag.active
            drag = nil
            hide_box()
            if was_active then
                Selection.select_rect(x0, y0, x1, y1, add)
            else
                local e = Selection.select_at(x1, y1, add)
                local now = real_time()
                if e and mine(e) and last_click.entity and Selection.type_of(e) == Selection.type_of(last_click.entity)
                   and now - last_click.time <= sel_cfg.double_click and last_click.entity == e then
                    Selection.select_same_type(e, true, add)
                    last_click.entity = nil
                else
                    last_click.entity, last_click.time = e, now
                end
            end
        end
    end
    -- Number keys: control groups
    if sel_cfg.groups and not UI.wants_keyboard() then
        for i, key in ipairs(DIGITS) do
            if Input.KeyPressed(Key[key]) then
                if ctrl_down() then Selection.assign_group(i)
                elseif shift_down() then Selection.add_to_group(i); Selection.add(Selection.group(i))
                else
                    local now = real_time()
                    local again = last_group.n == i and now - last_group.time <= sel_cfg.double_click
                    Selection.recall_group(i, again)
                    last_group.n, last_group.time = i, now
                end
            end
        end
    end
end

-- Selection.enable([opts]): starts clicking, box dragging, double clicks, number-key groups and the rings under the selected
function Selection.enable(opts)
    Selection.configure(opts)
    sel_cfg.enabled = true
    if not Selection._handler then
        Selection._handler = Events.on("frame", function()
            if not sel_cfg.enabled then return end
            selection_input()
        end)
    end
    Strategy.add_markers("1selection", function(add)
        if not sel_cfg.rings or not sel_cfg.enabled then return end
        local c = sel_cfg.ring_color
        for _, e in ipairs(chosen) do
            if alive(e) then
                local p = world:position(e)
                local s = world:get(e, "Selectable")
                local r = (s and s.radius or 1) * 1.15
                add(p.x, p.z, r, r, 0, 1, c, 0.16)
            end
        end
    end)
end
function Selection.disable()
    sel_cfg.enabled = false
    Strategy.remove_markers("1selection")
    drag = nil
    hide_box()
end

-- units that died leave the selection
Events.on("frame", function()
    local dead = false
    for _, e in ipairs(chosen) do if not world:alive(e) then dead = true; break end end
    if dead then rebuild(chosen); changed() end
end)

-- ---------- Orders ----------

local Orders = {}
_G.Orders = Orders

local NAV_ARRIVED, NAV_FAILED = 2, 3
local queues = {}                                   -- unit -> { current = order, list = { order, ... } }
local order_cfg = { arrive = 1.2, retarget = 0.4, attack_interval = 1.0, spacing = 1.6 }

function Orders.configure(opts) for k, v in pairs(opts or {}) do order_cfg[k] = v end end

-- Orders.formation(n, spacing): n offsets { x, z } in a block around 0, 0, middle first
function Orders.formation(n, spacing)
    spacing = spacing or order_cfg.spacing
    local cols = math.ceil(math.sqrt(n))
    local rows = math.ceil(n / cols)
    local out = {}
    for i = 0, n - 1 do
        local c, r = i % cols, i // cols
        out[#out + 1] = { x = (c - (cols - 1) / 2) * spacing, z = (r - (rows - 1) / 2) * spacing }
    end
    table.sort(out, function(a, b) return a.x * a.x + a.z * a.z < b.x * b.x + b.z * b.z end)
    return out
end

local function queue_of(unit)
    local q = queues[unit]
    if not q then q = { list = {} }; queues[unit] = q end
    return q
end

local function begin(unit, order)
    local q = queue_of(unit)
    q.current = order
    order.started = true
    order.timer = 0
    order.leg = order.leg or 1
    if order.kind == "move" then
        local goal = order.point
        if order.offset then goal = vector3(goal.x + order.offset.x, goal.y, goal.z + order.offset.z) end
        order.goal = goal
    end
    Events.emit("orders.started", unit, order)
    if order.kind == "move" then
        Navigation.SetTarget(unit, order.goal)
    elseif order.kind == "patrol" then
        local p = order.points[order.leg]
        Navigation.SetTarget(unit, vector3(p.x, p.y, p.z))
    elseif order.kind == "hold" or order.kind == "stop" then
        Navigation.Stop(unit)
    end
end

local function finish(unit, reason)
    local q = queues[unit]
    if not q or not q.current then return end
    local order = q.current
    q.current = nil
    Events.emit("orders.finished", unit, order, reason or "done")
    local nextorder = table.remove(q.list, 1)
    if nextorder then begin(unit, nextorder)
    else Events.emit("orders.idle", unit) end
end

-- Orders.give(units, order [, queued]): order = { kind = "move" | "attack" | "patrol" | "hold" | "stop", ... }
function Orders.give(units, order, queued)
    local list = as_list(units)
    local offsets
    if order.kind == "move" and #list > 1 and order.spread ~= false then offsets = Orders.formation(#list, order.spacing) end
    for i, unit in ipairs(list) do
        if alive(unit) then
            local o = {}
            for k, v in pairs(order) do o[k] = v end
            if offsets then o.offset = offsets[i] end
            local q = queue_of(unit)
            if queued and (q.current or #q.list > 0) then
                q.list[#q.list + 1] = o
            else
                if q.current then Events.emit("orders.finished", unit, q.current, "replaced") end
                q.list = {}
                begin(unit, o)
            end
        end
    end
end

function Orders.move(units, point, queued, opts)
    local o = { kind = "move", point = plain(point) }
    for k, v in pairs(opts or {}) do o[k] = v end
    Orders.give(units, o, queued)
end
function Orders.attack(units, target, queued, opts)
    local o = { kind = "attack", target = target, range = 2.0 }
    for k, v in pairs(opts or {}) do o[k] = v end
    Orders.give(units, o, queued)
end
function Orders.patrol(units, points, queued)
    local pts = {}
    for i, p in ipairs(points) do pts[i] = plain(p) end
    Orders.give(units, { kind = "patrol", points = pts }, queued)
end
function Orders.hold(units, queued) Orders.give(units, { kind = "hold" }, queued) end
function Orders.stop(units)
    for _, unit in ipairs(as_list(units)) do
        local q = queues[unit]
        if q then
            if q.current then Events.emit("orders.finished", unit, q.current, "stopped") end
            queues[unit] = nil
        end
        if alive(unit) then Navigation.Stop(unit) end
    end
end

function Orders.current(unit) local q = queues[unit]; return q and q.current end
function Orders.queued(unit)
    local q = queues[unit]
    local out = {}
    if q then for i, o in ipairs(q.list) do out[i] = o end end
    return out
end
function Orders.count(unit)
    local q = queues[unit]
    return q and ((q.current and 1 or 0) + #q.list) or 0
end

local function flat_dist(a, b) return math.sqrt(dist2(a, b)) end

local function step_unit(unit, q, dt)
    local o = q.current
    local pos = world:position(unit)
    if o.kind == "move" then
        local st = Navigation.State(unit)
        if st == NAV_ARRIVED or flat_dist(pos, o.goal) <= (o.arrive or order_cfg.arrive) * 0.5 then finish(unit, "arrived")
        elseif st == NAV_FAILED then finish(unit, "failed") end
    elseif o.kind == "patrol" then
        local p = o.points[o.leg]
        local st = Navigation.State(unit)
        if st == NAV_ARRIVED or st == NAV_FAILED or flat_dist(pos, p) <= (o.arrive or order_cfg.arrive) then
            o.leg = o.leg % #o.points + 1
            local n = o.points[o.leg]
            Navigation.SetTarget(unit, vector3(n.x, n.y, n.z))
            Events.emit("orders.waypoint", unit, o, o.leg)
        end
    elseif o.kind == "attack" then
        if not alive(o.target) then finish(unit, "target_gone"); return end
        local tp = world:position(o.target)
        local d = flat_dist(pos, tp)
        o.timer = (o.timer or 0) + dt
        if d <= (o.range or 2) then
            if o.chasing then Navigation.Stop(unit); o.chasing = false end
            o.cooldown = (o.cooldown or 0) - dt
            if o.cooldown <= 0 then
                o.cooldown = o.interval or order_cfg.attack_interval
                Events.emit("orders.attack", unit, o.target)
            end
        else
            if not o.chasing or o.timer >= order_cfg.retarget then
                o.timer = 0
                o.chasing = true
                Navigation.SetTarget(unit, tp)
            end
        end
    end
    -- hold and stop stay as they are until another order comes
end

local function orders_frame(dt)
    for unit, q in pairs(queues) do
        if not world:alive(unit) then
            queues[unit] = nil
        elseif q.current then
            step_unit(unit, q, dt)
        end
    end
end
Events.on("frame", orders_frame)

-- Where a unit is going, for drawing: its order's points
function Orders.waypoints(unit)
    local q = queues[unit]
    local out = {}
    if not q then return out end
    local function add(o)
        if o.kind == "move" then out[#out + 1] = o.goal or o.point
        elseif o.kind == "patrol" then for _, p in ipairs(o.points) do out[#out + 1] = p end
        elseif o.kind == "attack" and alive(o.target) then out[#out + 1] = plain(world:position(o.target)) end
    end
    if q.current then add(q.current) end
    for _, o in ipairs(q.list) do add(o) end
    return out
end

-- Orders.enable([opts]): right click gives the selection an order (shift queues): move on the ground, attack on a unit of
-- another team. opts.team is the player's own team; opts.can_attack(unit, target) may say no.
local order_input = { enabled = false, team = 0 }
function Orders.enable(opts)
    for k, v in pairs(opts or {}) do order_input[k] = v end
    order_input.enabled = true
    if not Orders._handler then
        Orders._handler = Events.on("frame", function()
            if not order_input.enabled or not Input.MousePressed(Mouse.RIGHT) or UI.wants_mouse() or placing() then return end
            local units = Selection.get()
            if #units == 0 then return end
            local hit = Physics.pick and Physics.pick({ models = true })
            if not hit then return end
            local target = hit.entity
            while target and not world:has(target, "Selectable") do target = world:parent(target) end
            local queued = shift_down()
            if target then
                local s = world:get(target, "Selectable")
                if s.team ~= order_input.team and (not order_input.can_attack or order_input.can_attack(units[1], target)) then
                    Orders.attack(units, target, queued)
                    return
                end
            end
            Orders.move(units, hit.point, queued)
        end)
    end
    Strategy.add_markers("3orders", function(add)
        if not order_input.markers then return end
        for _, e in ipairs(Selection.get()) do
            for _, p in ipairs(Orders.waypoints(e)) do add(p.x, p.z, 0.5, 0.5, 0, 0, { r = 90, g = 255, b = 120, a = 160 }, 1) end
        end
    end)
end
function Orders.disable() order_input.enabled = false end
function Orders.show_markers(on) order_input.markers = on ~= false end

-- ---------- Placement ----------

local Placement = {}
_G.Placement = Placement

local pcfg = { cell = 2.0, origin = { x = 0, y = 0, z = 0 }, max_slope = 25, max_height_diff = 1.0, team = 0,
               good = { r = 90, g = 255, b = 120, a = 255 }, bad = { r = 255, g = 80, b = 80, a = 255 } }
local occupied = {}                                  -- "x,y" -> entity
local ghost, ghost_def, ghost_rot, ghost_cell = nil, nil, 0, nil

local function ckey(x, y) return x .. "," .. y end

-- Placement.setup{ cell, origin, max_slope (degrees), max_height_diff (metres across the footprint), team (for fog),
-- good, bad (ghost colours) }
function Placement.setup(opts)
    for k, v in pairs(opts or {}) do pcfg[k] = v end
    local o = pcfg.origin
    pcfg.origin = { x = o.x or 0, y = o.y or 0, z = o.z or 0 }
    return pcfg
end

function Placement.snap(point)
    return math.floor((point.x - pcfg.origin.x) / pcfg.cell), math.floor((point.z - pcfg.origin.z) / pcfg.cell)
end

local function dims(def, rot)
    local w, h = def.size and def.size[1] or 1, def.size and def.size[2] or 1
    if rot % 2 == 1 then w, h = h, w end
    return w, h
end

-- Placement.cell_for(def, point, rot) -> the cell (x, y) of the footprint's corner that centres it on the point
function Placement.cell_for(def, point, rot)
    local w, h = dims(def, rot or 0)
    return math.floor((point.x - pcfg.origin.x) / pcfg.cell - w / 2 + 0.5), math.floor((point.z - pcfg.origin.z) / pcfg.cell - h / 2 + 0.5)
end

-- Placement.center(def, x, y, rot) -> the world point in the middle of the footprint, on the ground
function Placement.center(def, cx, cy, rot)
    local w, h = dims(def, rot or 0)
    local x = pcfg.origin.x + (cx + w / 2) * pcfg.cell
    local z = pcfg.origin.z + (cy + h / 2) * pcfg.cell
    local ok, y = pcall(Terrain.HeightAt, x, z)
    return vector3(x, ok and y or pcfg.origin.y, z)
end

function Placement.cells(def, cx, cy, rot)
    local w, h = dims(def, rot or 0)
    local out = {}
    for j = 0, h - 1 do for i = 0, w - 1 do out[#out + 1] = { x = cx + i, y = cy + j } end end
    return out
end

function Placement.occupant(x, y)
    local e = occupied[ckey(x, y)]
    if e and not world:alive(e) then occupied[ckey(x, y)] = nil; return nil end
    return e
end

function Placement.occupy(entity, x, y, w, h)
    for j = 0, (h or 1) - 1 do for i = 0, (w or 1) - 1 do occupied[ckey(x + i, y + j)] = entity end end
end
function Placement.release(entity)
    for k, e in pairs(occupied) do if e == entity then occupied[k] = nil end end
end
function Placement.clear() occupied = {} end

-- Placement.can_place(def, x, y [, rot]) -> true, or false and why: "outside", "blocked", "steep", "uneven", "unexplored", "custom"
function Placement.can_place(def, cx, cy, rot)
    rot = rot or 0
    local cells = Placement.cells(def, cx, cy, rot)
    local lo, hi = math.huge, -math.huge
    local min_ny = math.cos(math.rad(pcfg.max_slope))
    local explored = Fog.Active() and def.require_explored ~= false
    for _, c in ipairs(cells) do
        local wx = pcfg.origin.x + (c.x + 0.5) * pcfg.cell
        local wz = pcfg.origin.z + (c.y + 0.5) * pcfg.cell
        local okh, h = pcall(Terrain.HeightAt, wx, wz)
        if okh then
            if not Terrain.Contains(wx, wz) then return false, "outside" end
            if Terrain.IsHole(wx, wz) then return false, "outside" end
            lo, hi = math.min(lo, h), math.max(hi, h)
            if Terrain.NormalAt(wx, wz).y < min_ny then return false, "steep" end
        end
        if Placement.occupant(c.x, c.y) then return false, "blocked" end
        if explored and not Fog.Explored(pcfg.team, wx, wz) then return false, "unexplored" end
    end
    if hi - lo > (def.max_height_diff or pcfg.max_height_diff) then return false, "uneven" end
    if def.check then
        local ok, why = def.check(cx, cy, rot, cells)
        if ok == false then return false, why or "custom" end
    end
    return true
end

local function tint_tree(e, c)
    local m = world:get(e, "Model")
    if m then m.tint = color(c.r, c.g, c.b, c.a) end
    for _, child in ipairs(world:children(e)) do tint_tree(child, c) end
end

local function make(def)
    if def.prefab then return Prefab.spawn(def.prefab) end
    if def.content then return Content.spawn(def.content[1], def.content[2]) end
    local e = world:spawn(def.name or "Building")
    if def.model then world:add(e, "Model", { path = def.model }) end
    return e
end

-- Placement.place(def, x, y [, rot]) -> the new entity: puts it there without a preview or any checking
function Placement.place(def, cx, cy, rot)
    rot = rot or 0
    local e = make(def)
    if not e then return nil end
    local w, h = dims(def, rot)
    local p = Placement.center(def, cx, cy, rot)
    world:set_position(e, p)
    local t = world:get(e, "Transform")
    if t then
        local half = math.rad(rot * 90) / 2
        t.rotation = quaternion(0, math.sin(half), 0, math.cos(half))
    end
    if def.team and not world:has(e, "Selectable") then world:add(e, "Selectable", { team = def.team, radius = math.max(w, h) * pcfg.cell * 0.6 }) end
    if def.blocks ~= false then
        local dw, dh = dims(def, 0)
        world:add(e, "NavObstacle", { size = vector3(dw * pcfg.cell, def.height or 3, dh * pcfg.cell), offset = vector3(0, (def.height or 3) / 2, 0), show = false })
    end
    Placement.occupy(e, cx, cy, w, h)
    if def.on_place then def.on_place(e, cx, cy, rot) end
    Events.emit("placement.placed", def, e, cx, cy, rot)
    return e
end

local function drop_ghost()
    if ghost and world:alive(ghost) then world:destroy(ghost) end
    ghost = nil
end

-- Placement.start(def): shows a preview that follows the mouse, snapped to the grid, green where it fits and red where
-- it does not. Left click places (shift keeps placing), R turns it, right click and Escape cancel.
-- def = { size = { w, h } (cells), prefab | content = { kind, id } | model, blocks, height, check, on_place, team }
function Placement.start(def)
    drop_ghost()
    ghost_def, ghost_rot, ghost_cell = def, def.rotation or 0, nil
    ghost = make(def)
    if ghost then
        -- no collider or script on the preview: it only shows
        if world:has(ghost, "Collider") then world:remove(ghost, "Collider") end
        if world:has(ghost, "RigidBody") then world:remove(ghost, "RigidBody") end
    end
    Events.emit("placement.started", def)
end

function Placement.cancel()
    if not ghost_def then return end
    local def = ghost_def
    drop_ghost()
    ghost_def = nil
    Events.emit("placement.cancelled", def)
end
function Placement.active() return ghost_def end
function Placement.rotate(steps)
    if ghost_def then ghost_rot = (ghost_rot + (steps or 1)) % 4 end
end
function Placement.rotation() return ghost_rot end

local last_ok = false
local function placement_frame()
    placed_frame = ghost_def ~= nil
    if not ghost_def then return end
    if Input.KeyPressed(Key.R) then Placement.rotate(1) end
    if Input.KeyPressed(Key.ESCAPE) or Input.MousePressed(Mouse.RIGHT) then Placement.cancel(); return end
    local hit = Physics.pick and not UI.wants_mouse() and Physics.pick({ models = false })
    if not hit then return end
    local cx, cy = Placement.cell_for(ghost_def, hit.point, ghost_rot)
    ghost_cell = { x = cx, y = cy }
    local ok, why = Placement.can_place(ghost_def, cx, cy, ghost_rot)
    last_ok = ok
    if ghost then
        world:set_position(ghost, Placement.center(ghost_def, cx, cy, ghost_rot))
        local t = world:get(ghost, "Transform")
        if t then
            local half = math.rad(ghost_rot * 90) / 2
            t.rotation = quaternion(0, math.sin(half), 0, math.cos(half))
        end
        tint_tree(ghost, ok and pcfg.good or pcfg.bad)
    end
    if Input.MousePressed(Mouse.LEFT) and ok then
        local def, rot = ghost_def, ghost_rot
        Placement.place(def, cx, cy, rot)
        if not (Input.KeyDown(Key.LEFT_SHIFT) or Input.KeyDown(Key.RIGHT_SHIFT)) then
            drop_ghost()
            ghost_def = nil
        end
    elseif Input.MousePressed(Mouse.LEFT) then
        Events.emit("placement.refused", ghost_def, why, cx, cy)
    end
end

-- ghost position and result without the mouse, for scripts and tests
function Placement.preview(cx, cy)
    if not ghost_def then return false end
    ghost_cell = { x = cx, y = cy }
    local ok, why = Placement.can_place(ghost_def, cx, cy, ghost_rot)
    last_ok = ok
    if ghost then
        world:set_position(ghost, Placement.center(ghost_def, cx, cy, ghost_rot))
        tint_tree(ghost, ok and pcfg.good or pcfg.bad)
    end
    return ok, why
end

function Placement.confirm()
    if not ghost_def or not ghost_cell or not last_ok then return nil end
    local def, rot = ghost_def, ghost_rot
    local e = Placement.place(def, ghost_cell.x, ghost_cell.y, rot)
    drop_ghost()
    ghost_def = nil
    return e
end

Events.on("frame", placement_frame)

Strategy.add_markers("0placement", function(add)
    if not ghost_def or not ghost_cell then return end
    local w, h = dims(ghost_def, ghost_rot)
    local p = Placement.center(ghost_def, ghost_cell.x, ghost_cell.y, ghost_rot)
    local c = last_ok and pcfg.good or pcfg.bad
    add(p.x, p.z, w * pcfg.cell / 2, h * pcfg.cell / 2, 0, 3, { r = c.r, g = c.g, b = c.b, a = 220 }, 0.06)
end)

-- ---------- Minimap helper ----------

local Minimap = _G.Minimap or {}
_G.Minimap = Minimap

-- Minimap.orders(element [, opts]): a right click on the map sends the selection there (shift queues). opts.team as Orders.enable.
function Minimap.orders(element, opts)
    UI.connect(element, "map_clicked", function(e, button)
        if button ~= 1 then return end
        local m = world:get(e, "Minimap")
        local okh, y = pcall(Terrain.HeightAt, m.click_x, m.click_z)
        Orders.move(Selection.get(), vector3(m.click_x, okh and y or 0, m.click_z), shift_down())
    end)
end

-- ---------- Saving ----------

local function plain_order(o)
    local c = {}
    for k, v in pairs(o) do
        if k ~= "goal" and k ~= "timer" and k ~= "cooldown" and k ~= "chasing" and k ~= "started" then c[k] = v end
    end
    return c
end

if Save and Save.register then
    Save.register("strategy.orders", {
        save = function()
            local out = {}
            for unit, q in pairs(queues) do
                if world:alive(unit) and (q.current or #q.list > 0) then
                    local list = {}
                    if q.current then list[1] = plain_order(q.current) end
                    for _, o in ipairs(q.list) do list[#list + 1] = plain_order(o) end
                    out[#out + 1] = { unit = unit, orders = list }
                end
            end
            return out
        end,
        load = function(t)
            queues = {}
            for _, rec in ipairs(t or {}) do
                if world:alive(rec.unit) then
                    local q = queue_of(rec.unit)
                    for i, o in ipairs(rec.orders) do
                        if i == 1 then begin(rec.unit, o) else q.list[#q.list + 1] = o end
                    end
                end
            end
        end,
    })
    Save.register("strategy.markers", {                              -- a game saved whole has the ground with the marks on it
        save = function() return { count = last_count } end,
        load = function(t) last_count = t and t.count or 0 end,
    })
    Save.register("strategy.groups", {
        save = function() local out = {}; for n, g in pairs(groups) do out[tostring(n)] = g end; return out end,
        load = function(t) groups = {}; for n, g in pairs(t or {}) do groups[tonumber(n)] = g end end,
    })
    Save.register("strategy.fog", {
        save = function()
            local out = {}
            if Fog.Active() then for team = 0, 7 do out[tostring(team)] = Fog.Dump(team) end end
            return out
        end,
        load = function(t)
            if next(t or {}) == nil then Fog.Clear() end               -- the saved game had none
            for team, text in pairs(t or {}) do Fog.Restore(tonumber(team), text) end
        end,
    })
end

-- The markers once a frame
Events.on("frame", draw_markers)
