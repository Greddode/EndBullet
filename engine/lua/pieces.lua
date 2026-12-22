-- Pieces: hand-made rooms and corridors for generated Grid levels. Run once at game start (content.c), after grid.lua.
-- A piece is a small map (drawn in text) with doors; the generator joins pieces into a level and the editor's tile tool
-- saves them. Documented in game_runtime.h and the wiki page "Tile Grid".
--
-- A .piece file is JSON (or a .lua file returning the same table):
--   { "w": 9, "h": 7,                       -- optional: taken from rows
--     "rows": [ "#########", "#.......#", ... ],
--     "legend": { "#": { "tile": "wall", "solid": true },        -- solid: not walkable
--                 ".": "floor",                                    -- a plain tile id: walkable
--                 "M": { "tile": "floor", "spawn": ["monster", "rat"] },
--                 "@": { "tile": "floor", "mark": "start" } },     -- mark: Grid.stamp and layouts list it by name
--     "tags": ["room"], "weight": 1, "rotate": true,
--     "min": 0, "max": 3,                                          -- how many the generator may place (max: 0 = any)
--     "connectors": [ { "x": 4, "y": 0, "side": "N" } ] }          -- doors; left out: every walkable cell on the edge
-- A space in rows is an empty cell. Sides are N (up, -y), E (+x), S (+y) and W (-x): the way out of the piece.
local Pieces = {}
_G.Pieces = Pieces
local registry, order = {}, {}

local SIDES = { "N", "E", "S", "W" }
local SIDE_INDEX = { N = 1, E = 2, S = 3, W = 4 }
local DELTA = { N = { 0, -1 }, E = { 1, 0 }, S = { 0, 1 }, W = { -1, 0 } }
-- One quarter turn (rot 1) is the same turn Grid.set's rot makes: (x, y) -> (y, -x), so N becomes W, W becomes S...
local TURNED = { N = "W", W = "S", S = "E", E = "N" }
local OPPOSITE = { N = "S", S = "N", E = "W", W = "E" }

local function err(msg) Log.PrintError("Pieces: " .. msg) end

-- Turns a cell (x, y) of a w x h piece by rot quarter turns; returns the new x, y and the new w, h
local function turn_cell(x, y, w, h, rot)
    rot = rot % 4
    if rot == 0 then return x, y, w, h end
    if rot == 1 then return y, w - 1 - x, h, w end
    if rot == 2 then return w - 1 - x, h - 1 - y, w, h end
    return h - 1 - y, x, h, w
end

local function turn_side(side, rot)
    for _ = 1, rot % 4 do side = TURNED[side] end
    return side
end

-- Checks a definition and fills in what it leaves out. Returns the piece (a copy) or nil and a message.
local function build(id, def)
    if type(def) ~= "table" then return nil, "not a table" end
    local rows = def.rows
    if type(rows) ~= "table" or #rows == 0 then return nil, "no rows" end
    local legend = def.legend or {}
    local p = { id = id, tags = def.tags or {}, weight = def.weight or 1, rotate = def.rotate ~= false,
                min = def.min or 0, max = def.max or 0, name = def.name or id, cells = {}, h = #rows, w = 0 }
    for y, row in ipairs(rows) do
        if #row > p.w then p.w = #row end
    end
    if def.w and def.w > p.w then p.w = def.w end
    if def.h and def.h > p.h then p.h = def.h end
    for y = 1, #rows do
        for x = 1, #rows[y] do
            local ch = rows[y]:sub(x, x)
            if ch ~= " " then
                local spec = legend[ch]
                if spec == nil then return nil, "row " .. y .. " uses '" .. ch .. "', which is not in the legend" end
                if type(spec) == "string" then spec = { tile = spec } end
                p.cells[#p.cells + 1] = {
                    x = x - 1, y = y - 1, tile = spec.tile, rot = spec.rot or 0, spawn = spec.spawn, mark = spec.mark,
                    walk = spec.tile ~= nil and not spec.solid and spec.floor ~= false,
                }
            end
        end
    end
    local at = {}
    for _, c in ipairs(p.cells) do at[c.y * 65536 + c.x] = c end
    p.at = at
    p.connectors = {}
    if def.connectors then
        for _, c in ipairs(def.connectors) do
            if not SIDE_INDEX[c.side] then return nil, "a connector has side '" .. tostring(c.side) .. "' (use N, E, S or W)" end
            p.connectors[#p.connectors + 1] = { x = c.x, y = c.y, side = c.side }
        end
    else
        for _, c in ipairs(p.cells) do
            if c.walk then
                if c.y == 0 then p.connectors[#p.connectors + 1] = { x = c.x, y = c.y, side = "N" } end
                if c.x == p.w - 1 then p.connectors[#p.connectors + 1] = { x = c.x, y = c.y, side = "E" } end
                if c.y == p.h - 1 then p.connectors[#p.connectors + 1] = { x = c.x, y = c.y, side = "S" } end
                if c.x == 0 then p.connectors[#p.connectors + 1] = { x = c.x, y = c.y, side = "W" } end
            end
        end
    end
    return p
end

-- Pieces.define(id, def): adds (or replaces) a piece; returns true, or false and a message
function Pieces.define(id, def)
    local p, e = build(id, def)
    if not p then err(id .. ": " .. e); return false, e end
    if not registry[id] then order[#order + 1] = id end
    registry[id] = p
    return true
end

-- Pieces.load(path [, id]): reads a .piece file (id: the file's name without its folder and extension)
function Pieces.load(path, id)
    id = id or path:match("([^/\\]+)$"):gsub("%.%w+$", "")
    local t, e = Content._file(path)
    if not t then err(path .. ": " .. tostring(e)); return nil end
    if t.piece and not t.rows then t = t.piece end
    if not Pieces.define(id, t) then return nil end
    return id
end

function Pieces.has(id) return registry[id] ~= nil end
function Pieces.get(id) return registry[id] end
function Pieces.clear() registry, order = {}, {} end

-- Pieces.ids([tag]): the ids, sorted, that carry the tag (all when none is given)
function Pieces.ids(tag)
    local out = {}
    for _, id in ipairs(order) do
        local p = registry[id]
        local ok = tag == nil
        for _, t in ipairs(p.tags) do if t == tag then ok = true end end
        if ok then out[#out + 1] = id end
    end
    table.sort(out)
    return out
end

local function has_tag(p, tag)
    for _, t in ipairs(p.tags) do if t == tag then return true end end
    return false
end

-- The piece turned rot quarter turns: { w, h, cells = { {x, y, tile, rot, spawn, mark, walk} }, connectors = { {x, y, side} } }
local function turned(p, rot)
    rot = rot % 4
    local cells, conns = {}, {}
    local w, h = p.w, p.h
    if rot % 2 == 1 then w, h = p.h, p.w end
    for _, c in ipairs(p.cells) do
        local x, y = turn_cell(c.x, c.y, p.w, p.h, rot)
        cells[#cells + 1] = { x = x, y = y, tile = c.tile, rot = (c.rot + rot) % 4, spawn = c.spawn, mark = c.mark, walk = c.walk }
    end
    for _, c in ipairs(p.connectors) do
        local x, y = turn_cell(c.x, c.y, p.w, p.h, rot)
        conns[#conns + 1] = { x = x, y = y, side = turn_side(c.side, rot) }
    end
    return { w = w, h = h, cells = cells, connectors = conns }
end
Pieces.turned = turned

local function resolve(piece)
    if type(piece) == "string" then
        local p = registry[piece]
        if not p then error("Pieces: there is no piece '" .. piece .. "'", 3) end
        return p
    end
    return piece
end

-- Grid.stamp(piece, x, y [, rot [, opts]]): puts the piece on the grid with its top-left corner at cell x, y (after turning it
-- rot quarter turns). opts = { floor = 0 }. Returns { x, y, w, h, marks = { name = { {x, y} } }, spawned = { entities },
-- connectors = { {x, y, side} } } in grid cells.
function Grid.stamp(piece, x, y, rot, opts)
    opts = opts or {}
    local p = resolve(piece)
    local t = turned(p, rot or 0)
    local result = { x = x, y = y, w = t.w, h = t.h, marks = {}, spawned = {}, connectors = {} }
    for _, c in ipairs(t.cells) do
        local gx, gy = x + c.x, y + c.y
        if c.tile then Grid.set(gx, gy, c.tile, { rot = c.rot, floor = opts.floor }) end
        if c.spawn then
            local sp = c.spawn
            local kind, id = sp[1], sp[2]
            if type(sp) == "string" then kind, id = sp:match("([^:]+):(.+)") end
            result.spawned[#result.spawned + 1] = Content.spawn(kind, id, Grid.to_world(gx, gy, opts.floor))
        end
        if c.mark then
            local list = result.marks[c.mark] or {}
            result.marks[c.mark] = list
            list[#list + 1] = { x = gx, y = gy }
        end
    end
    for _, c in ipairs(t.connectors) do result.connectors[#result.connectors + 1] = { x = x + c.x, y = y + c.y, side = c.side } end
    return result
end

-- ---------- Generating a level from pieces ----------

local function pick_weighted(random, list, weight)
    local total = 0
    for _, v in ipairs(list) do total = total + weight(v) end
    if total <= 0 then return nil end
    local r = random:float() * total
    for _, v in ipairs(list) do
        r = r - weight(v)
        if r <= 0 then return v end
    end
    return list[#list]
end

-- Pieces.generate(opts): used by Grid.generate when opts.pieces is given. See Grid.generate.
function Pieces.generate(opts)
    local w, h = opts.w or 60, opts.h or 40
    local want = opts.count or opts.rooms or 10
    local random = opts.random or Random.new(opts.seed or 1)
    local corridor_max = opts.corridor_max or 3
    local pool = {}
    for _, id in ipairs(opts.pieces) do
        local p = registry[id]
        if p then pool[#pool + 1] = p
        elseif id:sub(1, 1) == "#" then            -- "#special": every piece with that tag
            for _, pid in ipairs(Pieces.ids(id:sub(2))) do pool[#pool + 1] = registry[pid] end
        else err("generate: there is no piece '" .. id .. "'") end
    end
    local layout = { w = w, h = h, floor = {}, cells = {}, rooms = {}, pieces = {}, marks = {} }
    for y = 0, h - 1 do layout.floor[y] = {}; layout.cells[y] = {} end
    local used = {}                                 -- id -> times placed
    local boxes = {}                                -- placed rectangles (pieces and corridors), for the overlap test

    local function free(x1, y1, x2, y2, except)     -- the rectangle, a cell of space around it, is empty (but for 'except')
        if x1 < 0 or y1 < 0 or x2 >= w or y2 >= h then return false end
        for i, b in ipairs(boxes) do
            if i ~= except and x1 - 1 <= b.x2 and x2 + 1 >= b.x1 and y1 - 1 <= b.y2 and y2 + 1 >= b.y1 then return false end
        end
        return true
    end

    local open = {}                                 -- connectors (grid cells) that lead nowhere yet
    local function put(p, rot, x, y)                -- records a placed piece; returns its index
        local t = turned(p, rot)
        local idx = #boxes + 1
        boxes[idx] = { x1 = x, y1 = y, x2 = x + t.w - 1, y2 = y + t.h - 1 }
        for _, c in ipairs(t.cells) do
            layout.cells[y + c.y][x + c.x] = { tile = c.tile, rot = c.rot, spawn = c.spawn }
            if c.walk then layout.floor[y + c.y][x + c.x] = true end
            if c.mark then
                local list = layout.marks[c.mark] or {}
                layout.marks[c.mark] = list
                list[#list + 1] = { x = x + c.x, y = y + c.y }
            end
        end
        local room = { x = x, y = y, w = t.w, h = t.h, cx = x + t.w // 2, cy = y + t.h // 2, piece = p.id, rot = rot }
        layout.rooms[#layout.rooms + 1] = room
        layout.pieces[#layout.pieces + 1] = room
        used[p.id] = (used[p.id] or 0) + 1
        for _, c in ipairs(t.connectors) do open[#open + 1] = { x = x + c.x, y = y + c.y, side = c.side, box = idx, fails = 0 } end
        return idx
    end

    local function turns(p)
        if not p.rotate then return { 0 } end
        local r = { 0, 1, 2, 3 }
        random:shuffle(r)
        return r
    end

    -- Tries to hang p off the open connector o; returns true when placed
    local function attach(o, p)
        for _, rot in ipairs(turns(p)) do
            local t = turned(p, rot)
            local need = OPPOSITE[o.side]
            local cands = {}
            for _, c in ipairs(t.connectors) do if c.side == need then cands[#cands + 1] = c end end
            random:shuffle(cands)
            local d = DELTA[o.side]
            local len = corridor_max > 0 and random:int(0, corridor_max) or 0
            for _, c in ipairs(cands) do
                -- the cell next to o's door, len cells of corridor further out, is where the new door's cell goes
                local cx, cy = o.x + d[1] * (len + 1), o.y + d[2] * (len + 1)
                local x, y = cx - c.x, cy - c.y
                local x2, y2 = x + t.w - 1, y + t.h - 1
                local ok = free(x, y, x2, y2, o.box)
                if ok and len > 0 then              -- the corridor must not run into anything either
                    local lo_x, hi_x = math.min(o.x, cx), math.max(o.x, cx)
                    local lo_y, hi_y = math.min(o.y, cy), math.max(o.y, cy)
                    for i, b in ipairs(boxes) do
                        if i ~= o.box and lo_x - 1 <= b.x2 and hi_x + 1 >= b.x1 and lo_y - 1 <= b.y2 and hi_y + 1 >= b.y1 then ok = false end
                    end
                end
                if ok then
                    for i = 1, len do
                        local gx, gy = o.x + d[1] * i, o.y + d[2] * i
                        layout.floor[gy][gx] = true
                    end
                    -- the piece's own door cell and the placed door cell must line up with the straight corridor
                    put(p, rot, x, y)
                    return true, { x = o.x, y = o.y, to_x = cx, to_y = cy, len = len }
                end
            end
        end
        return false
    end

    -- The first piece: the 'start' (id or #tag) else any, in the middle of the map
    local first
    if opts.start then
        local s = registry[opts.start]
        if not s and opts.start:sub(1, 1) == "#" then
            local ids = Pieces.ids(opts.start:sub(2))
            s = registry[ids[random:int(1, math.max(#ids, 1))]]
        end
        first = s
    end
    first = first or pick_weighted(random, pool, function(p) return p.weight end)
    if not first then return layout end
    local rot0 = first.rotate and random:int(0, 3) or 0
    local t0 = turned(first, rot0)
    put(first, rot0, math.max(0, w // 2 - t0.w // 2), math.max(0, h // 2 - t0.h // 2))
    layout.links = {}

    local todo = {}                                 -- required pieces first
    for _, id in ipairs(opts.required or {}) do
        if registry[id] then todo[#todo + 1] = registry[id] else err("generate: required piece '" .. id .. "' does not exist") end
    end
    for _, p in ipairs(pool) do
        for _ = 1, (p.min or 0) do todo[#todo + 1] = p end
    end
    local function allowed(p)
        local cap = p.max
        return cap == 0 or (used[p.id] or 0) < cap
    end

    local attempts = 0
    local limit = (want + #todo) * 40 + 40
    while (#layout.pieces < want or #todo > 0) and attempts < limit and #open > 0 do
        attempts = attempts + 1
        local oi = random:int(1, #open)
        local o = open[oi]
        local p
        if #todo > 0 then p = todo[1] end
        if not p then
            local list = {}
            for _, c in ipairs(pool) do if allowed(c) then list[#list + 1] = c end end
            p = pick_weighted(random, list, function(c) return c.weight end)
        end
        if not p then break end
        local ok, link = attach(o, p)
        if ok then
            if #todo > 0 and todo[1] == p then table.remove(todo, 1) end
            layout.links[#layout.links + 1] = link
            table.remove(open, oi)
            -- the new piece's own door that faces back is joined too: drop it from the open list
            for i = #open, 1, -1 do
                local c = open[i]
                if c.box == #boxes and c.x == link.to_x and c.y == link.to_y and c.side == OPPOSITE[o.side] then table.remove(open, i) end
            end
        else
            o.fails = o.fails + 1
            if o.fails >= 12 then table.remove(open, oi) end
        end
        if #todo > 0 and attempts > limit // 2 then todo = {} end    -- cannot place them: stop insisting
    end
    layout.pieces_placed = #layout.pieces
    layout.open = open                              -- doors that lead nowhere (Grid.build walls them in)
    local marks = layout.marks
    local s, e = marks.start and marks.start[1], marks.exit and marks.exit[1]
    local fr, lr = layout.rooms[1], layout.rooms[#layout.rooms]
    layout.start = s or { x = fr.cx, y = fr.cy }
    layout.exit = e or { x = lr.cx, y = lr.cy }
    return layout
end

return true
