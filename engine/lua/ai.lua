-- Path (A* and flood fill over any grid of cells) and AI (state machines that think in real time or in turns).
-- Both work on the Grid's cells by default and on your own rules through callbacks. Run once at game start
-- (content.c). Documented in game_runtime.h.

-- ---------- Path ----------

local Path = {}
_G.Path = Path

local function key(x, y) return (x + 32768) * 65536 + (y + 32768) end

-- A binary min-heap of { f, node }
local function heap_push(h, item)
    local n = #h + 1
    h[n] = item
    while n > 1 do
        local p = n // 2
        if h[p][1] <= h[n][1] then break end
        h[p], h[n] = h[n], h[p]
        n = p
    end
end

local function heap_pop(h)
    local top, last = h[1], h[#h]
    h[#h] = nil
    local n = #h
    if n > 0 then
        h[1] = last
        local i = 1
        while true do
            local l, r, m = i * 2, i * 2 + 1, i
            if l <= n and h[l][1] < h[m][1] then m = l end
            if r <= n and h[r][1] < h[m][1] then m = r end
            if m == i then break end
            h[i], h[m] = h[m], h[i]
            i = m
        end
    end
    return top
end

local ORTHO = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } }
local DIAG = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } }

local function rules(opts)
    opts = opts or {}
    local floor = opts.floor
    local walk = opts.walkable or function(x, y) return Grid.walkable(x, y, floor) end
    local cost = opts.cost or function(x, y) return Grid.cost(x, y, floor) end
    local blocked = opts.blocked
    -- passable(x, y): you may stand there
    local function passable(x, y) return walk(x, y) and not (blocked and blocked(x, y)) end
    return passable, cost, opts
end

-- Path.find(sx, sy, gx, gy [, opts]) -> { {x, y}, ... } (the cells to walk, start left out, goal last), total cost
-- or nil if there is no way. opts: floor; diagonals (no cutting corners; a diagonal step costs 1.41x); walkable(x, y) and
-- cost(x, y) (default: the Grid's); blocked(x, y) (cells you may not enter, e.g. other monsters); adjacent (stop next to
-- the goal, for reaching something that stands on a blocked cell); max_cost; max_nodes (default 4096).
function Path.find(sx, sy, gx, gy, opts)
    local passable, cost, o = rules(opts)
    local diagonals, adjacent = o.diagonals, o.adjacent
    local max_nodes, max_cost = o.max_nodes or 4096, o.max_cost
    local function done(x, y)
        if adjacent then return math.abs(x - gx) + math.abs(y - gy) == 1 or (diagonals and math.max(math.abs(x - gx), math.abs(y - gy)) == 1 and not (x == gx and y == gy)) end
        return x == gx and y == gy
    end
    if not adjacent and not passable(gx, gy) then return nil end
    local function h(x, y)
        local dx, dy = math.abs(x - gx), math.abs(y - gy)
        if diagonals then return (dx + dy) + (1.4142 - 2) * math.min(dx, dy) end
        return dx + dy
    end
    local g, from, closed = { [key(sx, sy)] = 0 }, {}, {}
    local open = {}
    heap_push(open, { h(sx, sy), sx, sy })
    local expanded = 0
    while #open > 0 do
        local _, x, y = table.unpack(heap_pop(open))
        local k = key(x, y)
        if not closed[k] then
            closed[k] = true
            if done(x, y) then
                local out, cx, cy = {}, x, y
                local total = g[k]
                while not (cx == sx and cy == sy) do
                    table.insert(out, 1, { x = cx, y = cy })
                    local p = from[key(cx, cy)]
                    cx, cy = p[1], p[2]
                end
                return out, total
            end
            expanded = expanded + 1
            if expanded > max_nodes then return nil end
            local function try(dx, dy, step)
                local nx, ny = x + dx, y + dy
                if closed[key(nx, ny)] or not passable(nx, ny) then return end
                local c = cost(nx, ny)
                if not c then return end
                local ng = g[k] + c * step
                if max_cost and ng > max_cost then return end
                local nk = key(nx, ny)
                if not g[nk] or ng < g[nk] then
                    g[nk] = ng
                    from[nk] = { x, y }
                    heap_push(open, { ng + h(nx, ny), nx, ny })
                end
            end
            for _, d in ipairs(ORTHO) do try(d[1], d[2], 1) end
            if diagonals then
                for _, d in ipairs(DIAG) do
                    -- no squeezing between two diagonal walls
                    if passable(x + d[1], y) and passable(x, y + d[2]) then try(d[1], d[2], 1.4142) end
                end
            end
        end
    end
    return nil
end

-- Path.reachable(sx, sy, budget [, opts]) -> array of { x, y, cost } of every cell you can reach for at most budget
-- (the start included, cost 0), cheapest first. Same opts as find. For movement ranges in turn-based games.
function Path.reachable(sx, sy, budget, opts)
    local passable, cost, o = rules(opts)
    local diagonals = o.diagonals
    local best, order, open = { [key(sx, sy)] = 0 }, {}, {}
    heap_push(open, { 0, sx, sy })
    local closed = {}
    while #open > 0 do
        local f, x, y = table.unpack(heap_pop(open))
        local k = key(x, y)
        if not closed[k] then
            closed[k] = true
            order[#order + 1] = { x = x, y = y, cost = f }
            local function try(dx, dy, step)
                local nx, ny = x + dx, y + dy
                if closed[key(nx, ny)] or not passable(nx, ny) then return end
                local c = cost(nx, ny)
                if not c then return end
                local ng = f + c * step
                if ng > budget then return end
                local nk = key(nx, ny)
                if not best[nk] or ng < best[nk] then best[nk] = ng; heap_push(open, { ng, nx, ny }) end
            end
            for _, d in ipairs(ORTHO) do try(d[1], d[2], 1) end
            if diagonals then
                for _, d in ipairs(DIAG) do
                    if passable(x + d[1], y) and passable(x, y + d[2]) then try(d[1], d[2], 1.4142) end
                end
            end
        end
    end
    return order
end

-- Path.distance(sx, sy, gx, gy [, opts]) -> the cost of the cheapest way, or nil
function Path.distance(sx, sy, gx, gy, opts)
    local _, total = Path.find(sx, sy, gx, gy, opts)
    return total
end

-- ---------- AI ----------

local AI = { defs = {}, brains = {}, order = {}, interval = 0.25 }
_G.AI = AI

local Brain = {}
Brain.__index = Brain

-- AI.define(name, { start = "idle", states = { idle = { enter = fn(brain), think = fn(brain), exit = fn(brain) } } })
-- think runs when the brain decides: every AI.interval seconds in real time, once per AI.take_turns() in turn mode.
function AI.define(name, def) AI.defs[name] = def end

-- AI.attach(entity, name | def [, settings]) -> brain. settings are kept in brain.cfg (sight, home, target ...).
function AI.attach(e, def, settings)
    if type(def) == "string" then
        local d = AI.defs[def]
        if not d then error("AI.attach: no behaviour called " .. def, 2) end
        def = d
    end
    local b = setmetatable({ entity = e, def = def, cfg = settings or {}, mem = {}, clock = 0 }, Brain)
    b.home = { Grid.to_cell(world:position(e)) }
    AI.brains[e] = b
    AI.order[#AI.order + 1] = e
    b:set_state(def.start or "idle")
    return b
end

function AI.detach(e)
    AI.brains[e] = nil
    for i, v in ipairs(AI.order) do if v == e then table.remove(AI.order, i) break end end
end

function AI.brain(e) return AI.brains[e] end

function AI.occupied(x, y)                      -- is a brain's entity standing on that cell?
    for e, b in pairs(AI.brains) do
        local cx, cy = b:cell()
        if cx == x and cy == y then return true end
    end
    return false
end

function Brain:cell()
    local x, y, f = Grid.to_cell(world:position(self.entity))
    return x, y, f
end

function Brain:set_state(name)
    local st = self.def.states[name]
    if not st then error("AI: no state called " .. tostring(name), 2) end
    local old = self.def.states[self.state]
    if old and old.exit then old.exit(self) end
    local from = self.state
    self.state = name
    self.route = nil
    if st.enter then st.enter(self) end
    Events.emit("ai.state", self.entity, name, from)
end

-- brain:sees(other [, range]) -> true if other (an entity) is within range cells and in line of sight
function Brain:sees(other, range)
    if not world:alive(other) then return false end
    local x, y, f = self:cell()
    local ox, oy = Grid.to_cell(world:position(other))
    local r = range or self.cfg.sight or 8
    if math.max(math.abs(ox - x), math.abs(oy - y)) > r then return false end
    return Grid.line_of_sight(x, y, ox, oy, f)
end

function Brain:distance_to(other)                -- cells, diagonals counted as one; huge if gone
    if not world:alive(other) then return math.huge end
    local x, y = self:cell()
    local ox, oy = Grid.to_cell(world:position(other))
    return math.max(math.abs(ox - x), math.abs(oy - y))
end

local function others_block(self)
    return function(x, y)
        for e, b in pairs(AI.brains) do
            if e ~= self.entity and world:alive(e) then
                local cx, cy = b:cell()
                if cx == x and cy == y then return true end
            end
        end
        return false
    end
end

-- brain:path_to(x, y [, opts]) -> a path (see Path.find) that avoids other brains' cells
function Brain:path_to(x, y, opts)
    local sx, sy, f = self:cell()
    opts = opts or {}
    local o = { floor = f, diagonals = self.cfg.diagonals, blocked = opts.blocked or others_block(self), adjacent = opts.adjacent,
                max_cost = opts.max_cost, max_nodes = opts.max_nodes }
    return Path.find(sx, sy, x, y, o)
end

-- brain:move(path): follow a path. In turn mode it takes one step now; in real time it walks it at cfg.speed
-- (default 2 cells a second) over the next frames. Emits "ai.moved"(entity, x, y) for each cell entered.
function Brain:move(path)
    if not path or #path == 0 then self.route = nil; return false end
    if Clock.mode() == "turn" then
        local c = path[1]
        local f = select(3, self:cell())
        world:set_position(self.entity, Grid.to_world(c.x, c.y, f))
        Events.emit("ai.moved", self.entity, c.x, c.y)
    else
        self.route = path
    end
    return true
end

function Brain:walking() return self.route ~= nil end

function Brain:wander(radius)                    -- a random walkable neighbour, from the AI's own Random stream
    local x, y, f = self:cell()
    AI.random = AI.random or Random.new(1)
    local n = Grid.neighbors(x, y, false, true, f)
    local free, block = {}, others_block(self)
    for _, c in ipairs(n) do
        local hx, hy = self.home[1], self.home[2]
        if not block(c.x, c.y) and (not radius or math.max(math.abs(c.x - hx), math.abs(c.y - hy)) <= radius) then free[#free + 1] = c end
    end
    if #free == 0 then return false end
    return self:move({ free[AI.random:int(1, #free)] })
end

local function walk_route(b, dt)
    local r = b.route
    if not r then return end
    local target = r[1]
    local f = select(3, b:cell())
    local goal = Grid.to_world(target.x, target.y, f)
    local p = world:position(b.entity)
    local dx, dz = goal.x - p.x, goal.z - p.z
    local dist = math.sqrt(dx * dx + dz * dz)
    local step = (b.cfg.speed or 2) * Grid.config().cell * dt
    if dist <= step then
        world:set_position(b.entity, goal)
        table.remove(r, 1)
        Events.emit("ai.moved", b.entity, target.x, target.y)
        if #r == 0 then b.route = nil end
    else
        world:set_position(b.entity, vector3(p.x + dx / dist * step, goal.y, p.z + dz / dist * step))
    end
end

local function think(b)
    local st = b.def.states[b.state]
    if st and st.think then st.think(b) end
end

-- AI.take_turns(): in turn mode, every brain thinks once, in the order they were attached. Emits "ai.turn_done".
function AI.take_turns()
    AI._zone(true)
    local snapshot = { table.unpack(AI.order) }
    for _, e in ipairs(snapshot) do
        local b = AI.brains[e]
        if b then
            if world:alive(e) then think(b) elseif not Content._parked(e) then AI.detach(e) end      -- (a parked level's brains wait)
        end
    end
    AI._zone(false)
    Events.emit("ai.turn_done")
end

Events.on("frame", function(dt)
    if Clock.mode() == "turn" or #AI.order == 0 then return end
    AI._zone(true)
    for _, e in ipairs({ table.unpack(AI.order) }) do
        local b = AI.brains[e]
        if b then
            if not world:alive(e) then
                if not Content._parked(e) then AI.detach(e) end      -- (a parked level's brains wait)
            else
                walk_route(b, dt)
                b.clock = b.clock + dt
                if b.clock >= (b.cfg.interval or AI.interval) then b.clock = 0; think(b) end
            end
        end
    end
    AI._zone(false)
end)

-- The "hunter" behaviour: idle (wander near home) -> chase the target when it is seen -> attack when next to it ->
-- back home when it is lost. cfg: target (entity or fn() -> entity), sight (8), give_up (distance, 14), reach (1),
-- wander (radius, 3; false: stand still), speed. "ai.attack"(entity, target) is emitted instead of any damage rules.
local function target_of(b)
    local t = b.cfg.target
    if type(t) == "function" then t = t() end
    return t
end

AI.define("hunter", {
    start = "idle",
    states = {
        idle = {
            think = function(b)
                local t = target_of(b)
                if t and b:sees(t) then return b:set_state("chase") end
                if b.cfg.wander ~= false and not b:walking() then b:wander(b.cfg.wander or 3) end
            end,
        },
        chase = {
            think = function(b)
                local t = target_of(b)
                if not t or not world:alive(t) or b:distance_to(t) > (b.cfg.give_up or 14) then return b:set_state("return") end
                if b:distance_to(t) <= (b.cfg.reach or 1) and b:sees(t, (b.cfg.reach or 1)) then
                    b.route = nil
                    return b:set_state("attack")
                end
                local tx, ty = Grid.to_cell(world:position(t))
                local path = b:path_to(tx, ty, { adjacent = true })
                if path then b:move(path) end
            end,
        },
        attack = {
            think = function(b)
                local t = target_of(b)
                if not t or not world:alive(t) then return b:set_state("return") end
                if b:distance_to(t) > (b.cfg.reach or 1) then return b:set_state("chase") end
                Events.emit("ai.attack", b.entity, t)
            end,
        },
        ["return"] = {
            think = function(b)
                local t = target_of(b)
                if t and b:sees(t) then return b:set_state("chase") end
                local x, y = b:cell()
                if x == b.home[1] and y == b.home[2] then return b:set_state("idle") end
                local path = b:path_to(b.home[1], b.home[2])
                if path then b:move(path) else b:set_state("idle") end
            end,
        },
    },
})

-- The "patrol" behaviour: walks cfg.route (an array of { x, y } cells) in a loop (cfg.pingpong: back and forth), waits
-- cfg.pause thinks at each stop (0), and chases then returns to the route when it sees cfg.target. Attacks like hunter.
local function patrol_next(b)
    local r = b.cfg.route
    if not r or #r == 0 then return nil end
    b.mem.i = b.mem.i or 0
    b.mem.dir = b.mem.dir or 1
    local n = b.mem.i + b.mem.dir
    if n > #r then
        if b.cfg.pingpong then b.mem.dir = -1; n = #r - 1 else n = 1 end
    elseif n < 1 then b.mem.dir = 1; n = 2 end
    b.mem.i = math.max(1, math.min(n, #r))
    return r[b.mem.i]
end

AI.define("patrol", {
    start = "walk",
    states = {
        walk = {
            think = function(b)
                local t = target_of(b)
                if t and b:sees(t) then return b:set_state("chase") end
                if b:walking() then return end
                local x, y = b:cell()
                local goal = b.mem.goal
                if not goal or (goal.x == x and goal.y == y) then
                    if goal and (b.mem.wait or 0) < (b.cfg.pause or 0) then b.mem.wait = (b.mem.wait or 0) + 1; return end
                    b.mem.wait = 0
                    goal = patrol_next(b)
                    b.mem.goal = goal
                    if not goal then return end
                end
                local path = b:path_to(goal.x, goal.y)
                if path then b:move(path) end
            end,
        },
        chase = {
            think = function(b)
                local t = target_of(b)
                if not t or not world:alive(t) or b:distance_to(t) > (b.cfg.give_up or 14) then return b:set_state("walk") end
                if b:distance_to(t) <= (b.cfg.reach or 1) then
                    b.route = nil
                    Events.emit("ai.attack", b.entity, t)
                    return
                end
                local tx, ty = Grid.to_cell(world:position(t))
                local path = b:path_to(tx, ty, { adjacent = true })
                if path then b:move(path) end
            end,
        },
    },
})

-- Moves to the reachable cell (within cfg.flee_steps = 6 cost) that scores best: score(x, y) -> number, higher is better.
local function best_cell(b, score)
    local x, y, f = b:cell()
    local block = others_block(b)
    local cells = Path.reachable(x, y, b.cfg.flee_steps or 6, { floor = f, blocked = block, diagonals = b.cfg.diagonals })
    local best, best_s
    for _, c in ipairs(cells) do
        local s = score(c.x, c.y, c.cost)
        if s and (not best_s or s > best_s) then best, best_s = c, s end
    end
    return best
end

local function dist_cells(ax, ay, bx, by) return math.max(math.abs(ax - bx), math.abs(ay - by)) end

-- The "flee" behaviour: while it sees cfg.target within cfg.fear (6 cells) it runs to the reachable cell farthest from it
-- (out of its sight if it can); when it is safe it stays put, or wanders if cfg.wander. Emits "ai.fled"(entity).
AI.define("flee", {
    start = "idle",
    states = {
        idle = {
            think = function(b)
                local t = target_of(b)
                if t and b:distance_to(t) <= (b.cfg.fear or 6) and b:sees(t, b.cfg.fear or 6) then return b:set_state("run") end
                if b.cfg.wander and not b:walking() then b:wander(b.cfg.wander) end
            end,
        },
        run = {
            think = function(b)
                local t = target_of(b)
                if not t or not world:alive(t) or b:distance_to(t) > (b.cfg.fear or 6) + 3 then return b:set_state("idle") end
                if b:walking() then return end
                local tx, ty = Grid.to_cell(world:position(t))
                local f = select(3, b:cell())
                local cell = best_cell(b, function(x, y, cost)
                    local d = dist_cells(x, y, tx, ty)
                    return d * 2 + (Grid.line_of_sight(x, y, tx, ty, f) and 0 or 3) - cost * 0.1     -- far, and hidden
                end)
                local x, y = b:cell()
                if cell and not (cell.x == x and cell.y == y) then
                    local path = b:path_to(cell.x, cell.y)
                    if path then Events.emit("ai.fled", b.entity); b:move(path) end
                end
            end,
        },
    },
})

-- The "ranged" behaviour: keeps between cfg.min_range (3) and cfg.range (7) cells of cfg.target with a clear line, moving
-- closer when too far or out of sight and backing off when too close, and emits "ai.shoot"(entity, target) every
-- cfg.cooldown (1) think when it has a shot.
AI.define("ranged", {
    start = "idle",
    states = {
        idle = {
            think = function(b)
                local t = target_of(b)
                if t and b:sees(t, b.cfg.sight or 10) then return b:set_state("fight") end
                if b.cfg.wander and not b:walking() then b:wander(b.cfg.wander) end
            end,
        },
        fight = {
            think = function(b)
                local t = target_of(b)
                if not t or not world:alive(t) or b:distance_to(t) > (b.cfg.give_up or 14) then return b:set_state("idle") end
                b.mem.cool = math.max(0, (b.mem.cool or 0) - 1)
                local range, min = b.cfg.range or 7, b.cfg.min_range or 3
                local d = b:distance_to(t)
                local sees = b:sees(t, range)
                if sees and d >= min then
                    if not b:walking() and b.mem.cool == 0 then
                        Events.emit("ai.shoot", b.entity, t)
                        b.mem.cool = b.cfg.cooldown or 1
                    end
                    return
                end
                if b:walking() then return end
                local tx, ty = Grid.to_cell(world:position(t))
                local f = select(3, b:cell())
                local cell = best_cell(b, function(x, y, cost)
                    local dd = dist_cells(x, y, tx, ty)
                    if dd < min or dd > range or not Grid.line_of_sight(x, y, tx, ty, f) then return nil end
                    return -cost                             -- the nearest good spot
                end)
                if cell then
                    local path = b:path_to(cell.x, cell.y)
                    if path then return b:move(path) end
                end
                if d > range then                            -- no good spot near: close in
                    local path = b:path_to(tx, ty, { adjacent = true })
                    if path then b:move(path) end
                end
            end,
        },
    },
})

return true
