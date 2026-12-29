-- The content registry, per-level state and game saves, in Lua over the engine's tables.
-- Run once when a game starts (content.c). Documented in game_runtime.h.
local Content, Level, Save = Content, Level, Save
local defs, specs, files = {}, {}, {}
Content._defs = defs             -- a definition in a script's variables is saved as its name (script_state.c)
local edata = {}                 -- entity -> its persistent table (Content.data)
local levels = {}                -- level name -> records of its content entities, from when the player left
local pending                    -- a loaded game waiting for its level to load
local forgetting = false         -- Content.forget() was called: the next level change records nothing
local START = "<start>"

local function err(msg) Log.PrintError("Content: " .. msg) end

local function deepcopy(v, seen)
    if type(v) ~= "table" then return v end
    seen = seen or {}
    if seen[v] then return seen[v] end
    local c = {}
    seen[v] = c
    for k, x in pairs(v) do c[deepcopy(k, seen)] = deepcopy(x, seen) end
    return c
end

-- ---------- Definitions ----------

-- Content.kind(kind, { defaults = {...}, required = {"name", ...} }): what every definition of a kind
-- starts from (shallow copy; tables inside are copied) and the fields it must have
function Content.kind(kind, spec)
    specs[kind] = { defaults = (spec and spec.defaults) or {}, required = (spec and spec.required) or {} }
    defs[kind] = defs[kind] or {}
end

function Content.define(kind, id, def)
    if type(kind) ~= "string" or type(id) ~= "string" or type(def) ~= "table" then
        err("define(kind, id, table) expects a string, a string and a table"); return false
    end
    local spec = specs[kind]
    local d = {}
    if spec then for k, v in pairs(spec.defaults) do d[k] = deepcopy(v) end end
    for k, v in pairs(def) do d[k] = v end
    d.id = id
    d.kind = kind
    if spec then
        for _, field in ipairs(spec.required) do
            if d[field] == nil then err(kind .. " \"" .. id .. "\" has no \"" .. field .. "\""); return false end
        end
    end
    defs[kind] = defs[kind] or {}
    defs[kind][id] = d
    return true
end

local function load_table(path, t)
    local n = 0
    if type(t._kinds) == "table" then
        for kind, spec in pairs(t._kinds) do Content.kind(kind, spec) end
    end
    for kind, list in pairs(t) do
        if kind ~= "_kinds" and type(list) == "table" then
            for id, def in pairs(list) do
                if Content.define(kind, id, def) then n = n + 1 end
            end
        end
    end
    return n
end

-- Content.load(path): a .json or .lua file (project-relative) shaped { kind = { id = {definition}, ... }, ... },
-- plus an optional _kinds = { kind = { defaults, required } } read first. Returns how many definitions it added.
function Content.load(path)
    local t, e = Content._file(path)
    if not t then err(path .. ": " .. tostring(e)); return 0 end
    local known = false
    for _, p in ipairs(files) do if p == path then known = true end end
    if not known then files[#files + 1] = path end
    return load_table(path, t)
end

function Content.reload()                     -- every file again; entities keep what they already took from a definition
    defs = {}
    Content._defs = defs
    for kind in pairs(specs) do defs[kind] = {} end
    local n = 0
    for _, p in ipairs(files) do
        local t = Content._file(p)
        if t then n = n + load_table(p, t) end
    end
    return n
end

function Content.has(kind, id) return defs[kind] ~= nil and defs[kind][id] ~= nil end
function Content.get(kind, id) return defs[kind] and defs[kind][id] end       -- shared: do not change it (Content.copy)
function Content.copy(kind, id) return deepcopy(Content.get(kind, id)) end

function Content.ids(kind)
    local out = {}
    for id in pairs(defs[kind] or {}) do out[#out + 1] = id end
    table.sort(out)
    return out
end

function Content.kinds()
    local out = {}
    for k in pairs(defs) do out[#out + 1] = k end
    table.sort(out)
    return out
end

-- ---------- Entities made from content ----------

-- A ContentRef component (kind, id) says an entity is "this item / this monster". Placed in a scene in the editor
-- or made by Content.spawn, it gets its definition's stats and name. Fields of a definition the engine reads:
--   prefab = "path"      what Content.spawn makes (else a bare entity)
--   name = "Goblin"      the entity's name
--   stats = { hp = 30, max_hp = 30, speed = { base = 4, min = 0 } }     Stats.define for each
local function apply(e, ref)
    local def = Content.get(ref.kind, ref.id)
    if not def then err("entity " .. tostring(e) .. " refers to " .. ref.kind .. " \"" .. ref.id .. "\", which is not defined"); ref.applied = true; return end
    if def.name and world:name(e) == "" then world:set_name(e, def.name) end
    if def.stats then
        for name, spec in pairs(def.stats) do Stats.define(e, name, spec) end
    end
    ref.applied = true
end

-- Gives every ContentRef entity that has not got its definition yet its definition (new scenes, Level.add)
function Content.apply_pending()
    if Grid then Grid._dirty() end                 -- scenes and levels bring tiles
    local n = 0
    for e, ref in world:each("ContentRef") do
        if not ref.applied then apply(e, ref); n = n + 1 end
    end
    return n
end

function Content.spawn(kind, id, position, parent)
    local def = Content.get(kind, id)
    if not def then error("Content.spawn: no " .. tostring(kind) .. " \"" .. tostring(id) .. "\"", 2) end
    local e
    if def.prefab then
        e = Prefab.spawn(def.prefab, position or vector3(0, 0, 0), parent)
    else
        e = world:spawn(def.name or id, parent)
        if position then world:set_position(e, position) end
    end
    local ref = world:add(e, "ContentRef")
    ref.kind, ref.id = kind, id
    apply(e, ref)
    return e
end

function Content.of(e)                         -- kind, id of an entity made from content (nil: none)
    local ref = world:get(e, "ContentRef")
    if ref and ref.kind ~= "" then return ref.kind, ref.id, Content.get(ref.kind, ref.id) end
end

function Content.entities(kind, id)            -- array of the entities made from content [of that kind [and id]]
    local out = {}
    for e, ref in world:each("ContentRef") do
        if (not kind or ref.kind == kind) and (not id or ref.id == id) then out[#out + 1] = e end
    end
    return out
end

function Content.find(kind, id) return Content.entities(kind, id)[1] end

-- Content.data(e): a table that belongs to the entity and is saved with it (quest flags, an inventory, ...)
function Content.data(e)
    edata[e] = edata[e] or {}
    return edata[e]
end

-- ---------- Per-level state and game saves ----------

local function pos3(e)
    local p = world:position(e)
    return { x = p.x, y = p.y, z = p.z }
end

local function record(e, ref)
    local t = world:get(e, "Transform")
    local rec = { kind = ref.kind, id = ref.id, name = world:name(e), pos = pos3(e), data = deepcopy(edata[e]) }
    if t then rec.rot = { x = t.rotation.x, y = t.rotation.y, z = t.rotation.z, w = t.rotation.w } end
    if world:has(e, "Stats") then rec.stats = Stats.dump(e) end
    local cell = world:get(e, "GridCell")
    if cell then rec.cell = { x = cell.x, y = cell.y, floor = cell.floor } end
    return rec
end

local function records(skip)
    local out = {}
    for e, ref in world:each("ContentRef") do
        if not (skip and skip[e]) and ref.kind ~= "" then out[#out + 1] = record(e, ref) end
    end
    return out
end

local function respawn(rec)
    if not Content.has(rec.kind, rec.id) then err("a saved " .. rec.kind .. " \"" .. rec.id .. "\" is no longer defined"); return end
    local e = Content.spawn(rec.kind, rec.id, vector3(rec.pos.x, rec.pos.y, rec.pos.z))
    if rec.name and rec.name ~= "" then world:set_name(e, rec.name) end
    if rec.rot then world:get(e, "Transform").rotation = quaternion(rec.rot.x, rec.rot.y, rec.rot.z, rec.rot.w) end
    if rec.stats then Stats.restore(e, rec.stats) end
    if rec.cell then world:add(e, "GridCell", rec.cell) end
    if rec.data then edata[e] = deepcopy(rec.data) end
    return e
end

-- Called by the runtime around Level.load: the level being left is remembered (its content entities, except
-- the kept ones), and when a remembered level loads again its scene's own content entities are replaced by
-- those records, so a monster killed there stays dead. Content.forget() clears it all (a new game).
function Content._level_leave(name, keep)
    if Strategy then Strategy._level_leave() end
    if pending then return end                  -- loading a game: what is here is going away unrecorded
    if forgetting then forgetting = false; return end
    local skip = {}
    for _, e in ipairs(keep or {}) do skip[e] = true end
    for e in world:each("ContentRef") do
        local p = world:parent(e)
        while p do if skip[p] then skip[e] = true end p = world:parent(p) end
    end
    levels[name ~= "" and name or START] = records(skip)
    for e in pairs(edata) do if not world:alive(e) and not Content._parked(e) then edata[e] = nil end end
end

-- A parked level coming back (Level.resume): its entities are the ones that were parked, with their Content.data. The records
-- taken when it was parked were only for a game saved meanwhile.
function Content._level_resume(name)
    levels[name ~= "" and name or START] = nil
    Content.apply_pending()
end

local function load_sections(game)
    if WorldCells then WorldCells.Forget() end           -- a save without cell changes has none
    for sname, t in pairs(game.sections or {}) do
        local spec = Save._sections[sname]
        if spec and spec.load then spec.load(t) end
    end
end

function Content._level_enter(name, build)
    name = name ~= "" and name or START
    local snapshot = levels[name]
    local game = pending
    pending = nil
    if game then                                         -- the save holds every content entity: none of these stay,
        local gone = {}                                  -- not the scene's own nor kept ones (they would come twice)
        for e in world:each("ContentRef") do gone[#gone + 1] = e end
        for _, e in ipairs(gone) do if world:alive(e) then world:destroy(e) end end
    elseif snapshot then
        for e, ref in world:each("ContentRef") do        -- the scene's own, not yet applied; kept ones are applied
            if not ref.applied then world:destroy(e) end
        end
    end
    if game then
        levels[name] = nil
        for _, rec in ipairs(game.entities or {}) do respawn(rec) end
        load_sections(game)
        Events.emit("game.loaded", game.slot, game.meta)
    elseif snapshot then
        levels[name] = nil
        for _, rec in ipairs(snapshot) do respawn(rec) end
    elseif build then
        build(name)                                  -- a level made by code, the first time it is entered
    end
    Content.apply_pending()
end

-- What Content and AI know about these entities ({ [entity] = true }), for a level that is saved whole, and given back.
-- 'known' is written together with the variables of the scripts, so what they share with it is still shared.
function Content._push_known(known, entities)
    known.data, known.brains = {}, {}
    for e, t in pairs(edata) do if entities[e] then known.data[e] = t end end
    if AI then for _, e in ipairs(AI.order) do if entities[e] then known.brains[#known.brains + 1] = { e, AI.brains[e] } end end end
end

function Content._take_known(known)
    if not known then return end
    for e, t in pairs(known.data) do edata[e] = t end
    for _, b in ipairs(known.brains) do
        if AI and b[2] then AI.brains[b[1]] = b[2]; AI.order[#AI.order + 1] = b[1] end
    end
end

-- A game whose levels were saved whole (Save.game): called when its entities are there, and when its scripts are too
function Content._game_state(game)
    edata, pending, levels = {}, nil, game.levels or {}
    if AI then AI.brains, AI.order = {}, {} end
    if Grid then Grid._dirty() end
    if game.random then Random.set_state(game.random) end
    if game.clock then Clock.restore(game.clock) end
    load_sections(game)
end

function Content._game_loaded(game)
    Content.apply_pending()
    Events.emit("game.loaded", game.slot, game.meta)
end

-- Content.forget() clears what every level remembers, and the level change that follows records nothing:
-- the start of a new game. Content.forget(name) clears one level.
function Content.forget(name)
    if name then levels[name] = nil else levels = {}; forgetting = true; if WorldCells then WorldCells.Forget() end end
end

-- ---------- Game saves (on top of Save.write / Save.read) ----------

Save._sections = {}

-- Save.register(name, { save = function() return table end, load = function(table) end }): a part of the
-- game (an inventory, quest log, settings) that goes into Save.game and comes back with Save.load_game
function Save.register(name, spec) Save._sections[name] = spec end

-- What changed in the world's cells (WorldCells component) is part of every game save
Save.register("world_cells", {
    save = function() if WorldCells then local s = WorldCells.State(); if s ~= "" then return s end end end,
    load = function(s) if WorldCells then WorldCells.Restore(type(s) == "string" and s or "") end end,
})

-- Save.game(slot [, meta]): the whole game: level, content entities (stats, positions, data), the other levels'
-- remembered state, Random, Clock and every registered section. meta (a table: a title, the party's level...) is
-- kept with it for Save.info. Returns true, or false and why.
-- While a level is parked, or with { whole = true } in options, every level is saved whole instead, the running one too: all entities
-- with all their components, timers that emit events and the variables of the scripts (docs/parking-levels.md).
function Save.game(slot, meta, options)
    local whole = Level._save(options and options.whole)
    local others = {}
    local here = Level.current() ~= "" and Level.current() or START
    for name, recs in pairs(levels) do if name ~= here then others[name] = recs end end
    local data = {
        version = whole and 2 or 1, whole = whole, slot = slot, meta = meta or {}, saved_at = os.time(),
        level = Level.current(), entities = not whole and records() or nil, levels = others,
        random = Random.state(), clock = Clock.state(), sections = {},
    }
    for name, spec in pairs(Save._sections) do
        if spec.save then data.sections[name] = spec.save() end
    end
    local ok, why = Save.write(slot, data)
    if ok then Events.emit("game.saved", slot) end
    return ok, why
end

-- Save.info(slot) -> { meta, saved_at, level } without loading the game (nil: no such save)
function Save.info(slot)
    local d = Save.read(slot)
    if not d or d.version == nil then return nil end
    return { meta = d.meta, saved_at = d.saved_at, level = d.level }
end

-- Save.load_game(slot [, { keep = { e, ... } }]): loads its level (next frame, like Level.load; keep as there) and puts
-- everything back. false if missing. A game whose levels were saved whole replaces everything, kept entities too: they are in it.
function Save.load_game(slot, opts)
    local d = Save.read(slot)
    if not d or (d.version ~= 1 and d.version ~= 2) then return false end
    if d.whole then Level._load_saved(d); return true end
    levels = d.levels or {}
    if d.random then Random.set_state(d.random) end
    if d.clock then Clock.restore(d.clock) end
    pending = d
    local keep = opts and opts.keep
    if d.level and d.level ~= "" then
        if Content._exists(d.level) then Level.load(d.level, { keep = keep, _saved = true })
        else Level.load(d.level, { keep = keep, _saved = true, build = function() end }) end   -- a level made by code: its entities are in the save
    elseif Level.current() == "" then             -- saved in the starting scene, which is still loaded: do it now
        Content._level_enter("")
    else                                          -- saved in the starting scene, now elsewhere: the project's main scene
        local start = Content._start_scene()
        if start ~= "" and Content._exists(start) then Level.load(start, { keep = keep, _saved = true })
        else Content._level_enter("") end
    end
    return true
end

return true
