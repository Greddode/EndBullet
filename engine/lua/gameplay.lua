-- Inventory, Dialogue and Shop: the rules behind an inventory screen, a conversation and a store, with no UI in them
-- (the Widgets table, widgets.lua, shows them). Items come from Content (kind "item": name, icon, stack, value, ...).
-- Run once at game start (content.c). Documented in game_runtime.h.

-- ---------- Inventory ----------

local Inventory = {}
_G.Inventory = Inventory
Inventory.__index = Inventory

local function item_def(item) return Content.get("item", item) end
local function stack_max(item)
    local d = item_def(item)
    return d and d.stack or 1
end

local function changed(inv) Events.emit("inventory.changed", inv) end

-- Inventory.new(size [, { accept = function(inv, slot, item) -> bool, name = "bag" }]) -> inv
-- Slots 1..size hold { item = "potion", n = 3 } or nothing. inv.money is a number the Shop uses.
function Inventory.new(size, opts)
    opts = opts or {}
    return setmetatable({ size = size, slots = {}, money = 0, accept = opts.accept, name = opts.name or "inventory" }, Inventory)
end

function Inventory:get(i) return self.slots[i] end

function Inventory:can_hold(i, item)
    return i >= 1 and i <= self.size and (not self.accept or self.accept(self, i, item) ~= false)
end

-- inv:add(item, n) -> how many did not fit (0: all of it went in). Fills stacks first, then empty slots.
function Inventory:add(item, n)
    n = n or 1
    local max = stack_max(item)
    for i = 1, self.size do
        local s = self.slots[i]
        if n > 0 and s and s.item == item and s.n < max and self:can_hold(i, item) then
            local put = math.min(n, max - s.n)
            s.n = s.n + put; n = n - put
        end
    end
    for i = 1, self.size do
        if n > 0 and not self.slots[i] and self:can_hold(i, item) then
            local put = math.min(n, max)
            self.slots[i] = { item = item, n = put }; n = n - put
        end
    end
    changed(self)
    return n
end

function Inventory:count(item)
    local c = 0
    for i = 1, self.size do
        local s = self.slots[i]
        if s and s.item == item then c = c + s.n end
    end
    return c
end

function Inventory:has(item, n) return self:count(item) >= (n or 1) end

function Inventory:free()                       -- empty slots
    local f = 0
    for i = 1, self.size do if not self.slots[i] then f = f + 1 end end
    return f
end

function Inventory:room_for(item, n)            -- could n of item be added?
    n = n or 1
    local max, room = stack_max(item), 0
    for i = 1, self.size do
        local s = self.slots[i]
        if s and s.item == item then room = room + (max - s.n)
        elseif not s and self:can_hold(i, item) then room = room + max end
    end
    return room >= n
end

-- inv:remove(item, n) -> how many were removed (up to n), taking from the last stacks first
function Inventory:remove(item, n)
    n = n or 1
    local removed = 0
    for i = self.size, 1, -1 do
        local s = self.slots[i]
        if s and s.item == item and removed < n then
            local take = math.min(s.n, n - removed)
            s.n = s.n - take; removed = removed + take
            if s.n == 0 then self.slots[i] = nil end
        end
    end
    if removed > 0 then changed(self) end
    return removed
end

function Inventory:set(i, item, n)              -- puts exactly this in a slot (nil item: empties it)
    self.slots[i] = item and { item = item, n = n or 1 } or nil
    changed(self)
end

-- Inventory.transfer(src, i, dst, j [, n]): moves n (default the whole stack) from slot i of src to slot j of dst:
-- into an empty slot, onto the same item (up to its stack size), or swapping places with a different one.
-- Returns true if something moved.
function Inventory.transfer(src, i, dst, j, n)
    local a = src.slots[i]
    if not a or (src == dst and i == j) then return false end
    n = math.min(n or a.n, a.n)
    if not dst:can_hold(j, a.item) then return false end
    local b = dst.slots[j]
    if not b then
        dst.slots[j] = { item = a.item, n = n }
        a.n = a.n - n
        if a.n == 0 then src.slots[i] = nil end
    elseif b.item == a.item then
        local put = math.min(n, stack_max(b.item) - b.n)
        if put <= 0 then return false end
        b.n = b.n + put; a.n = a.n - put
        if a.n == 0 then src.slots[i] = nil end
    else
        if n ~= a.n or not src:can_hold(i, b.item) then return false end       -- a swap moves whole stacks
        src.slots[i], dst.slots[j] = b, a
    end
    changed(src)
    if dst ~= src then changed(dst) end
    return true
end

function Inventory:to_table()                   -- for Save sections: plain data
    local t = { size = self.size, money = self.money, slots = {} }
    for i = 1, self.size do
        local s = self.slots[i]
        if s then t.slots[#t.slots + 1] = { i = i, item = s.item, n = s.n } end
    end
    return t
end

function Inventory:load_table(t)
    self.size = t.size or self.size
    self.money = t.money or 0
    self.slots = {}
    for _, s in ipairs(t.slots or {}) do self.slots[s.i] = { item = s.item, n = s.n } end
    changed(self)
end

-- ---------- Dialogue ----------

local Dialogue = { trees = {}, flags = {}, conditions = {}, actions = {} }
_G.Dialogue = Dialogue

-- Dialogue.define(id, { start = "greet", nodes = { greet = { speaker, text, choices = { { text, goto, if, do, once } }, next, do } } })
-- (or content of kind "dialogue", same shape). 'if' and 'do' are functions, or names given to Dialogue.condition /
-- Dialogue.action; they get (ctx). text may hold {flag} and {ctx.field} placeholders.
function Dialogue.define(id, tree) tree.id = id; Dialogue.trees[id] = tree end
function Dialogue.condition(name, fn) Dialogue.conditions[name] = fn end
function Dialogue.action(name, fn) Dialogue.actions[name] = fn end

local function lookup(id)
    return Dialogue.trees[id] or Content.get("dialogue", id)
end

local function check(cond, ctx)
    if cond == nil then return true end
    local fn = type(cond) == "function" and cond or Dialogue.conditions[cond]
    if not fn then Log.PrintError("Dialogue: no condition called " .. tostring(cond)); return false end
    return fn(ctx) and true or false
end

local function run(act, ctx)
    if act == nil then return end
    local fn = type(act) == "function" and act or Dialogue.actions[act]
    if not fn then Log.PrintError("Dialogue: no action called " .. tostring(act)); return end
    fn(ctx)
end

local function fill(text, ctx)
    return (text or ""):gsub("{([%w_%.]+)}", function(name)
        local v = Dialogue.flags[name]
        name = name:gsub("^ctx%.", "")
        if v == nil and ctx then
            v = ctx
            for part in name:gmatch("[^%.]+") do v = type(v) == "table" and v[part] or nil end
        end
        return v ~= nil and tostring(v) or "{" .. name .. "}"
    end)
end

local Runner = {}
Runner.__index = Runner

-- Dialogue.start(id | tree [, ctx]) -> runner: runner.speaker, runner.text, runner.choices ({ text, index } for the ones
-- allowed now), runner.done. runner:choose(i) picks a choice; runner:advance() goes on from a node that has none.
function Dialogue.start(id_or_tree, ctx)
    local tree = type(id_or_tree) == "table" and id_or_tree or lookup(id_or_tree)
    if not tree then error("Dialogue.start: no dialogue called " .. tostring(id_or_tree), 2) end
    local r = setmetatable({ tree = tree, ctx = ctx or {}, choices = {}, done = false }, Runner)
    Events.emit("dialogue.started", r)
    r:enter(tree.start or "start")
    return r
end

function Runner:finish()
    if self.done then return end
    self.done = true
    self.choices = {}
    Events.emit("dialogue.ended", self)
end

function Runner:enter(node_id)
    local node = self.tree.nodes and self.tree.nodes[node_id]
    if not node then
        if node_id ~= nil then Log.PrintError("Dialogue: no node called " .. tostring(node_id)) end
        return self:finish()
    end
    self.node, self.node_id = node, node_id
    run(node.do_, self.ctx)
    run(node["do"], self.ctx)
    self.speaker = node.speaker or self.tree.speaker or ""
    self.text = fill(node.text, self.ctx)
    self.choices = {}
    for i, c in ipairs(node.choices or {}) do
        local key = "dlg:" .. tostring(self.tree.id) .. ":" .. node_id .. ":" .. i
        if not (c.once and Dialogue.flags[key]) and check(c["if"], self.ctx) then
            self.choices[#self.choices + 1] = { text = fill(c.text, self.ctx), index = i, key = key }
        end
    end
    Events.emit("dialogue.node", self)
end

function Runner:choose(i)
    if self.done then return end
    local pick = self.choices[i]
    if not pick then return end
    local c = self.node.choices[pick.index]
    if c.once then Dialogue.flags[pick.key] = true end
    run(c["do"], self.ctx)
    if self.done then return end                       -- the action ended it (Runner:finish)
    if c["goto"] then self:enter(c["goto"]) else self:finish() end
end

function Runner:advance()
    if self.done or #self.choices > 0 then return end
    if self.node.next then self:enter(self.node.next) else self:finish() end
end

function Dialogue.set_flag(name, value) Dialogue.flags[name] = value end
function Dialogue.flag(name) return Dialogue.flags[name] end

Save.register("dialogue", {
    save = function() return Dialogue.flags end,
    load = function(t) Dialogue.flags = t or {} end,
})

-- ---------- Shop ----------

local Shop = {}
_G.Shop = Shop
Shop.__index = Shop

-- Shop.new{ stock = { { item = "potion", price = 10, qty = 5 }, ... }, buy_rate = 1, sell_rate = 0.5 } -> shop
-- price defaults to the item's value, qty (how many it has) to unlimited. buy_rate scales what the player pays,
-- sell_rate what the shop pays for the player's things (an item with no value, or sellable = false, is not bought).
function Shop.new(opts)
    opts = opts or {}
    local s = setmetatable({ stock = {}, buy_rate = opts.buy_rate or 1.0, sell_rate = opts.sell_rate or 0.5 }, Shop)
    for _, e in ipairs(opts.stock or {}) do s.stock[#s.stock + 1] = { item = e.item, price = e.price, qty = e.qty } end
    return s
end

function Shop:entry(item)
    for _, e in ipairs(self.stock) do if e.item == item then return e end end
end

function Shop:price(item)                         -- what the player pays for one, or nil
    local e = self:entry(item)
    local d = item_def(item)
    local base = e and e.price or (d and d.value)
    return base and math.max(1, math.floor(base * self.buy_rate + 0.5)) or nil
end

function Shop:sell_price(item)                    -- what the shop pays for one, or nil if it does not buy it
    local d = item_def(item)
    if not d or d.value == nil or d.sellable == false then return nil end
    return math.max(0, math.floor(d.value * self.sell_rate))
end

-- shop:buy(inv, item [, n]) -> true, or false and why: "unknown", "out_of_stock", "no_money", "no_room"
function Shop:buy(inv, item, n)
    n = n or 1
    local e = self:entry(item)
    local price = self:price(item)
    if not e or not price then return false, "unknown" end
    if e.qty and e.qty < n then return false, "out_of_stock" end
    local cost = price * n
    if inv.money < cost then return false, "no_money" end
    if not inv:room_for(item, n) then return false, "no_room" end
    inv.money = inv.money - cost
    inv:add(item, n)
    if e.qty then e.qty = e.qty - n end
    Events.emit("shop.bought", self, item, n, cost)
    return true
end

-- shop:sell(inv, slot [, n]) -> true, or false and why: "empty", "not_wanted"
function Shop:sell(inv, slot, n)
    local s = inv:get(slot)
    if not s then return false, "empty" end
    local each = self:sell_price(s.item)
    if not each then return false, "not_wanted" end
    n = math.min(n or 1, s.n)
    local item = s.item
    inv:remove(item, 0)
    s.n = s.n - n
    if s.n == 0 then inv.slots[slot] = nil end
    inv.money = inv.money + each * n
    Events.emit("inventory.changed", inv)
    local e = self:entry(item)
    if e and e.qty then e.qty = e.qty + n end
    Events.emit("shop.sold", self, item, n, each * n)
    return true
end

function Shop:to_table()                          -- stock levels, for saves
    local t = {}
    for i, e in ipairs(self.stock) do t[i] = { item = e.item, qty = e.qty } end
    return t
end

function Shop:load_table(t)
    for _, saved in ipairs(t or {}) do
        local e = self:entry(saved.item)
        if e then e.qty = saved.qty end
    end
end

return true
