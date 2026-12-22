-- Grid: tile-based levels made of entities, in Lua over Content. Run once at game start (content.c).
-- Documented in game_runtime.h.
local Grid = {}
_G.Grid = Grid
local cfg = { cell = 2.0, floor_height = 3.0, origin = { x = 0, y = 0, z = 0 }, kind = "tile" }
local index = {}              -- key -> entity
local dirty = true

local function key(x, y, floor) return ((floor + 128) * 65536 + (y + 32768)) * 65536 + (x + 32768) end

-- Grid.setup{ cell = 2, floor_height = 3, origin = vector3(), kind = "tile" }: cell size in metres, the height between
-- floors, where cell (0, 0) is, and the content kind tiles come from
function Grid.setup(opts)
    for k, v in pairs(opts or {}) do cfg[k] = v end
    cfg.origin = { x = cfg.origin.x, y = cfg.origin.y, z = cfg.origin.z }
    dirty = true
    return cfg
end

function Grid.config() return cfg end

function Grid.to_world(x, y, floor)
    return vector3(cfg.origin.x + x * cfg.cell, cfg.origin.y + (floor or 0) * cfg.floor_height, cfg.origin.z + y * cfg.cell)
end

function Grid.to_cell(p)
    local x = math.floor((p.x - cfg.origin.x) / cfg.cell + 0.5)
    local y = math.floor((p.z - cfg.origin.z) / cfg.cell + 0.5)
    local f = math.floor((p.y - cfg.origin.y) / cfg.floor_height + 0.5)
    return x, y, f
end

function Grid._dirty() dirty = true end

local function rebuild()
    index = {}
    for e, cell in world:each("GridCell") do index[key(cell.x, cell.y, cell.floor)] = e end
    dirty = false
end

local function lookup(x, y, floor)
    if dirty then rebuild() end
    local k = key(x, y, floor or 0)
    local e = index[k]
    if e and not world:alive(e) then index[k] = nil; return nil end
    return e
end

function Grid.entity(x, y, floor) return lookup(x, y, floor) end

function Grid.get(x, y, floor)                 -- the tile id at a cell, or nil
    local e = lookup(x, y, floor)
    if not e then return nil end
    local ref = world:get(e, "ContentRef")
    return ref and ref.id or nil
end

function Grid.definition(x, y, floor)
    local e = lookup(x, y, floor)
    if not e then return nil end
    local ref = world:get(e, "ContentRef")
    return ref and Content.get(ref.kind, ref.id) or nil
end

function Grid.clear(x, y, floor)
    local e = lookup(x, y, floor)
    if e then world:destroy(e); index[key(x, y, floor or 0)] = nil end
    return e ~= nil
end

function Grid.clear_all()
    for e in world:each("GridCell") do world:destroy(e) end
    index = {}
    dirty = false
end

-- Grid.set(x, y, tile [, { floor = 0, rot = 0 }]) -> entity. Replaces what was there. rot: quarter turns about Y.
function Grid.set(x, y, tile, opts)
    opts = opts or {}
    local floor = opts.floor or 0
    Grid.clear(x, y, floor)
    local e = Content.spawn(cfg.kind, tile, Grid.to_world(x, y, floor))
    world:add(e, "GridCell", { x = x, y = y, floor = floor })
    if opts.rot and opts.rot ~= 0 then
        local a = opts.rot * math.pi / 2
        world:get(e, "Transform").rotation = quaternion(0, math.sin(a / 2), 0, math.cos(a / 2))
    end
    if dirty then rebuild() end
    index[key(x, y, floor)] = e
    return e
end

function Grid.cells()                          -- array of { x, y, floor, tile, entity }
    local out = {}
    for e, cell in world:each("GridCell") do
        local ref = world:get(e, "ContentRef")
        out[#out + 1] = { x = cell.x, y = cell.y, floor = cell.floor, tile = ref and ref.id, entity = e }
    end
    return out
end

function Grid.bounds()                         -- x1, y1, x2, y2 of the cells, or nil when empty
    local x1, y1, x2, y2
    for e, cell in world:each("GridCell") do
        x1 = math.min(x1 or cell.x, cell.x); x2 = math.max(x2 or cell.x, cell.x)
        y1 = math.min(y1 or cell.y, cell.y); y2 = math.max(y2 or cell.y, cell.y)
    end
    return x1, y1, x2, y2
end

-- ---------- What a tile is (from its definition: solid, opaque, cost) ----------

function Grid.walkable(x, y, floor)            -- a tile is there and it is not solid
    local d = Grid.definition(x, y, floor)
    return d ~= nil and not d.solid
end

function Grid.opaque(x, y, floor)              -- blocks sight: opaque (default: solid); no tile counts as blocking
    local d = Grid.definition(x, y, floor)
    if not d then return true end
    if d.opaque ~= nil then return d.opaque end
    return d.solid == true
end

function Grid.cost(x, y, floor)                -- what it costs to step on (default 1); nil if not walkable
    local d = Grid.definition(x, y, floor)
    if not d or d.solid then return nil end
    return d.cost or 1
end

local ORTHO = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } }
local DIAG = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } }

-- Grid.neighbors(x, y [, diagonals [, only_walkable [, floor]]]) -> array of { x, y }
function Grid.neighbors(x, y, diagonals, only_walkable, floor)
    local out = {}
    local function add(d)
        local nx, ny = x + d[1], y + d[2]
        if not only_walkable or Grid.walkable(nx, ny, floor) then out[#out + 1] = { x = nx, y = ny } end
    end
    for _, d in ipairs(ORTHO) do add(d) end
    if diagonals then for _, d in ipairs(DIAG) do add(d) end end
    return out
end

-- Grid.line_of_sight(x0, y0, x1, y1 [, floor]): can (x0, y0) see (x1, y1)? A line of cells; every cell between must not be opaque.
function Grid.line_of_sight(x0, y0, x1, y1, floor)
    local dx, dy = math.abs(x1 - x0), math.abs(y1 - y0)
    local sx, sy = x0 < x1 and 1 or -1, y0 < y1 and 1 or -1
    local err = dx - dy
    local x, y = x0, y0
    while not (x == x1 and y == y1) do
        local e2 = 2 * err
        if e2 > -dy then err = err - dy; x = x + sx end
        if e2 < dx then err = err + dx; y = y + sy end
        if not (x == x1 and y == y1) and Grid.opaque(x, y, floor) then return false end
    end
    return true
end

-- ---------- Building ----------

function Grid.fill(x1, y1, x2, y2, tile, opts)
    local n = 0
    for y = math.min(y1, y2), math.max(y1, y2) do
        for x = math.min(x1, x2), math.max(x1, x2) do Grid.set(x, y, tile, opts); n = n + 1 end
    end
    return n
end

function Grid.box(x1, y1, x2, y2, tile, opts)   -- just the outline
    local n = 0
    for y = math.min(y1, y2), math.max(y1, y2) do
        for x = math.min(x1, x2), math.max(x1, x2) do
            if x == x1 or x == x2 or y == y1 or y == y2 then Grid.set(x, y, tile, opts); n = n + 1 end
        end
    end
    return n
end

-- Grid.load_map(source, legend [, opts]): a map drawn in text (a project file path, or the text itself), one character
-- a cell, the first line is row 0. legend maps a character to a tile id, or to a table
-- { tile = "floor", rot = 0, spawn = { "monster", "goblin" }, mark = "start" }; a character not in the legend (a space)
-- is an empty cell. Returns { w, h, marks = { name = { { x, y }, ... } }, spawned = { entities } }.
function Grid.load_map(source, legend, opts)
    opts = opts or {}
    local text = source
    if not source:find("\n") and (Content._exists(source) or source:find("[/\\]") or source:find("%.%w+$")) then   -- a file
        text = Content._text(source) or error("Grid.load_map: no file " .. source, 2)
    end
    text = text:gsub("\n+$", "")
    local result = { w = 0, h = 0, marks = {}, spawned = {} }
    local y = 0
    local started = false
    for line in (text .. "\n"):gmatch("(.-)\r?\n") do
        if line ~= "" then started = true end
        if started then                             -- blank lines before the map are skipped
            for x = 1, #line do
                local ch = line:sub(x, x)
                local spec = legend[ch]
                if spec then
                    if type(spec) == "string" then spec = { tile = spec } end
                    local cx = x - 1
                    if spec.tile then Grid.set(cx, y, spec.tile, { rot = spec.rot, floor = opts.floor }) end
                    if spec.spawn then
                        local sp = spec.spawn
                        local kind, id = sp[1], sp[2]
                        if type(sp) == "string" then kind, id = sp:match("([^:]+):(.+)") end
                        result.spawned[#result.spawned + 1] = Content.spawn(kind, id, Grid.to_world(cx, y, opts.floor))
                    end
                    if spec.mark then
                        local list = result.marks[spec.mark] or {}
                        result.marks[spec.mark] = list
                        list[#list + 1] = { x = cx, y = y }
                    end
                end
                result.w = math.max(result.w, x)
            end
            y = y + 1
            result.h = y
        end
    end
    return result
end

-- ---------- Generating ----------

-- Grid.generate{ w = 40, h = 30, rooms = 8, room_min = 4, room_max = 9, seed = n | random = Random.new(n) } -> layout
-- Rooms placed apart from each other, each joined to the one before by a corridor, so every floor cell
-- can be reached from every other. layout = { w, h, floor[y][x] = true, rooms = { {x, y, w, h} }, start = {x, y}, exit = {x, y} }.
-- Nothing is built yet: Grid.build(layout, tiles) makes the entities. The same seed always gives the same layout.
-- With pieces = { "crypt", "treasury", "#room" } (ids, or "#tag" for every piece with a tag) the level is put together from hand-made
-- pieces (pieces.lua) instead: count = how many (default 10), start = the first piece (id or "#tag"), required = { ids } that must
-- appear, corridor_max = longest corridor between two pieces (default 3, 0 = pieces touch). The layout also has cells[y][x] = the
-- piece's tile, pieces = { {x, y, w, h, piece, rot} }, marks = { name = { {x, y} } } and open = doors that lead nowhere.
function Grid.generate(opts)
    opts = opts or {}
    if opts.pieces then return Pieces.generate(opts) end       -- hand-made rooms (pieces.lua)
    local w, h = opts.w or 40, opts.h or 30
    local want, rmin, rmax = opts.rooms or 8, opts.room_min or 4, opts.room_max or 9
    local random = opts.random or Random.new(opts.seed or 1)
    local floor = {}
    for y = 0, h - 1 do floor[y] = {} end
    local rooms = {}
    for _ = 1, want * 30 do
        if #rooms >= want then break end
        local rw, rh = random:int(rmin, rmax), random:int(rmin, rmax)
        if rw + 2 <= w and rh + 2 <= h then
            local rx, ry = random:int(1, w - rw - 1), random:int(1, h - rh - 1)
            local ok = true
            for _, r in ipairs(rooms) do          -- keep one cell of rock between rooms
                if rx < r.x + r.w + 1 and rx + rw + 1 > r.x and ry < r.y + r.h + 1 and ry + rh + 1 > r.y then ok = false; break end
            end
            if ok then rooms[#rooms + 1] = { x = rx, y = ry, w = rw, h = rh, cx = rx + rw // 2, cy = ry + rh // 2 } end
        end
    end
    for _, r in ipairs(rooms) do
        for y = r.y, r.y + r.h - 1 do for x = r.x, r.x + r.w - 1 do floor[y][x] = true end end
    end
    local function carve_h(x1, x2, y) for x = math.min(x1, x2), math.max(x1, x2) do floor[y][x] = true end end
    local function carve_v(y1, y2, x) for y = math.min(y1, y2), math.max(y1, y2) do floor[y][x] = true end end
    for i = 2, #rooms do
        local a, b = rooms[i - 1], rooms[i]
        if random:chance(0.5) then carve_h(a.cx, b.cx, a.cy); carve_v(a.cy, b.cy, b.cx)
        else carve_v(a.cy, b.cy, a.cx); carve_h(a.cx, b.cx, b.cy) end
    end
    local first, last = rooms[1], rooms[#rooms]
    return {
        w = w, h = h, floor = floor, rooms = rooms,
        start = first and { x = first.cx, y = first.cy }, exit = last and { x = last.cx, y = last.cy },
    }
end

-- Grid.build(layout, { floor = "floor", wall = "wall" } [, { floor = 0 }]) -> number of tiles made
-- A floor tile on every floor cell and a wall tile on every rock cell next to one (diagonals count).
function Grid.build(layout, tiles, opts)
    opts = opts or {}
    local n = 0
    layout.spawned = layout.spawned or {}
    for y = 0, layout.h - 1 do
        for x = 0, layout.w - 1 do
            local cell = layout.cells and layout.cells[y][x]
            if cell then                                  -- a piece's own tile
                if cell.tile then Grid.set(x, y, cell.tile, { floor = opts.floor, rot = cell.rot }); n = n + 1 end
                if cell.spawn then
                    local sp = cell.spawn
                    local kind, id = sp[1], sp[2]
                    if type(sp) == "string" then kind, id = sp:match("([^:]+):(.+)") end
                    layout.spawned[#layout.spawned + 1] = Content.spawn(kind, id, Grid.to_world(x, y, opts.floor))
                end
            elseif layout.floor[y][x] then
                Grid.set(x, y, tiles.floor, opts); n = n + 1
            elseif tiles.wall then
                local near = false
                for dy = -1, 1 do for dx = -1, 1 do
                    local row = layout.floor[y + dy]
                    if row and row[x + dx] then near = true end
                end end
                if near then Grid.set(x, y, tiles.wall, opts); n = n + 1 end
            end
        end
    end
    return n
end

return true
