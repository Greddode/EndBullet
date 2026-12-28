// The part of the runtime that is written in JavaScript. Runs once, before any script.
// log(level, text): 0 info, 1 warning, 2 error. view, live, files: for saved games (js.c).
(function (log, view, live, files) {
    "use strict";
    const define = (name, value) => Object.defineProperty(globalThis, name, { value, writable: true, configurable: true, enumerable: false });

    // ---------- Text for people ----------

    function show(value, depth, seen) {
        if (typeof value === "string") return depth ? JSON.stringify(value) : value;
        if (typeof value === "bigint") return `${value}n`;
        if (typeof value === "function") return `[function ${value.name || "(no name)"}]`;
        if (value === null || typeof value !== "object") return String(value);
        if (value instanceof Error) return value.stack ? `${value}\n${value.stack}`.trimEnd() : String(value);
        if (seen.includes(value)) return "[itself]";
        if (depth > 3) return "{...}";
        seen = [...seen, value];
        const list = Array.isArray(value) || (value.length >= 0 && !Object.keys(value).includes("length") && typeof value.push === "function");
        const more = (n) => (n > 100 ? [`... ${n - 100} more`] : []);
        if (list) return `[${[...Array.from(value).slice(0, 100).map((x) => show(x, depth + 1, seen)), ...more(value.length)].join(", ")}]`;
        if (value instanceof Map) return `Map ${show(Object.fromEntries(value), depth, seen)}`;
        if (value instanceof Set) return `Set ${show([...value], depth, seen)}`;
        const keys = Object.keys(value);
        const parts = keys.slice(0, 100).map((k) => `${k}: ${show(value[k], depth + 1, seen)}`);
        const name = value.constructor && value.constructor !== Object && value.constructor.name ? `${value.constructor.name} ` : "";
        return parts.length ? `${name}{ ${[...parts, ...more(keys.length)].join(", ")} }` : `${name}{}`;
    }
    const line = (separator, values) => values.map((v) => show(v, 0, [])).join(separator);

    const say = (level) => (...values) => log(level, line(" ", values));
    define("console", { log: say(0), info: say(0), debug: say(0), warn: say(1), error: say(2) });
    define("print", (...values) => log(0, line("\t", values)));

    // ---------- Vectors ----------

    // The same as Lua's: numbers, or anything with the parts, which is copied
    const part = (value, name, index, otherwise) => {
        const x = Array.isArray(value) ? value[index] : value[name];
        if (x === undefined || x === null) return otherwise;
        if (typeof x !== "number") throw new TypeError(`${name}: expected a number`);
        return x;
    };
    const maker = (names, last) => (...given) => {
        const from = given.length && given[0] !== null && typeof given[0] === "object" ? given[0] : given;
        const v = {};
        for (let i = 0; i < names.length; i++) v[names[i]] = part(from, names[i], i, i === 3 ? last : 0);
        return v;
    };
    define("vector2", (x = 0, y = 0) => (typeof x === "object" || typeof y !== "number" || typeof x !== "number" ? general2(x, y) : { x, y }));
    define("vector3", (x = 0, y = 0, z = 0) =>
        typeof x !== "number" || typeof y !== "number" || typeof z !== "number" ? general3(x, y, z) : { x, y, z });
    const general2 = maker(["x", "y"], 0), general3 = maker(["x", "y", "z"], 0);
    define("vector4", maker(["x", "y", "z", "w"], 0));
    define("quaternion", maker(["x", "y", "z", "w"], 1));
    const color = maker(["r", "g", "b", "a"], 255);
    define("color", (...given) => {
        const c = color(...given);
        for (const k in c) c[k] = Math.round(Math.min(255, Math.max(0, c[k])));
        return c;
    });

    // ---------- Objects of the engine ----------

    // JSON of a live list is an array
    Object.defineProperty(Object.getPrototypeOf(Lua), "toJSON", {
        value() {
            const length = Object.getOwnPropertyDescriptor(this, "length");
            return length && !length.enumerable ? Array.from(this) : { ...this };
        },
    });

    // An entity script may extend this: then this.entity and this.world are there from the
    // beginning, and an editor knows what they are. A class of its own gets them after it is made.
    define("EntityScript", class EntityScript {
        constructor(entity) {
            this.entity = entity;
            this.world = world;
        }
    });

    // ---------- Saved games ----------
    //
    // What the scripts hold, as JSON: a list of objects that refer to each other by number, so what they share is still shared.
    // A value is itself (text, true, a number) or a list [kind, ...]. Classes and functions are written as the place they can be found
    // at, from a global or from what a file exports; the ones without a place are left out.

    // Every class, function and table of functions with a place: thing -> ["", "Math", "sin"] or ["scripts/a.js", "Unit"]
    function findPlaces() {
        const places = new Map();
        const look = (thing, place, depth) => {
            for (const key of Object.getOwnPropertyNames(thing)) {
                const property = Object.getOwnPropertyDescriptor(thing, key), value = property && property.value;
                if (value === null || (typeof value !== "object" && typeof value !== "function") || places.has(value) || live(value) || view(value)) continue;
                if (typeof value === "object" && !Object.values(Object.getOwnPropertyDescriptors(value)).some((p) => typeof p.value === "function")) continue;
                places.set(value, [...place, key]);
                if (depth) look(value, [...place, key], depth - 1);
            }
        };
        look(globalThis, [""], 1);
        for (const [name, exported] of Object.entries(files())) look(exported, [name], 1);
        return places;
    }
    const goTo = (place) => place.slice(1).reduce((at, key) => (at === undefined || at === null ? undefined : at[key]), place[0] === "" ? globalThis : files()[place[0]]);

    const shared = { save: (value) => Lua.Content._keep_object(value), load: (number) => Lua.Content._kept_object(number) };
    const exotic = ["Promise", "WeakMap", "WeakSet", "WeakRef", "Generator", "AsyncGenerator", "Error"];
    const tagOf = (value) => Object.prototype.toString.call(value).slice(8, -1);

    function save(scripts) {
        const places = findPlaces(), numbers = new Map(), objects = [], waiting = [], entities = new Map(scripts.map(([entity, object]) => [object, entity]));
        const LOST = Symbol();
        const write = (value) => {
            switch (typeof value) {
                case "string": case "boolean": return value;
                case "number": return Number.isFinite(value) && !Object.is(value, -0) ? value : ["n", Object.is(value, -0) ? "-0" : String(value)];
                case "bigint": return ["b", String(value)];
                case "undefined": return ["u"];
                case "symbol": return LOST;
            }
            if (value === null) return null;
            if (value === world) return ["w"];
            if (entities.has(value)) return ["i", entities.get(value)];
            if (places.has(value)) return ["p", places.get(value)];
            if (typeof value === "function") return LOST;
            const at = view(value);
            if (at) return ["v", ...at];
            if (!numbers.has(value)) {
                if (!live(value) && exotic.includes(tagOf(value))) return LOST;
                numbers.set(value, objects.length);
                waiting.push(value);
                objects.push(null);
            }
            return ["o", numbers.get(value)];
        };
        const some = (value) => { const written = write(value); return written === LOST ? ["u"] : written; };
        const fields = (value, skip, lost) => {
            const out = [];
            for (const [key, property] of Object.entries(Object.getOwnPropertyDescriptors(value))) {
                if (skip(key) || !("value" in property) || !property.enumerable) continue;
                const written = write(property.value);
                if (written !== LOST) out.push([key, written]); else if (lost) lost.push(key);
            }
            return out;
        };
        const index = (key) => /^(0|[1-9]\d*)$/.test(key);
        const describe = (value) => {
            if (live(value)) return { kind: "engine", number: shared.save(value) };
            const maker = Object.getPrototypeOf(value) && Object.getPrototypeOf(value).constructor;
            const known = { Date: () => [value.getTime()], RegExp: () => [value.source, value.flags], Map: () => [...value].map(([k, v]) => [some(k), some(v)]), Set: () => [...value].map(some) };
            if (Array.isArray(value)) return { kind: "Array", data: Array.from(value, some), fields: fields(value, index) };
            for (const kind in known) if (value instanceof globalThis[kind] && tagOf(value) === kind) return { kind, data: known[kind](), fields: fields(value, () => false) };
            if (value instanceof ArrayBuffer) return { kind: "ArrayBuffer", data: Array.from(new Uint8Array(value)) };
            if (ArrayBuffer.isView(value) && !(value instanceof DataView)) return { kind: value.constructor.name, data: Array.from(value, write) };
            const one = { kind: "Object", fields: fields(value, () => false) };
            if (Object.getPrototypeOf(value) === null) one.bare = true;
            else if (Object.getPrototypeOf(value) !== Object.prototype) {
                one.made_by = places.get(maker);
                if (!one.made_by) one.unknown = String((maker && maker.name) || "?");
            }
            return one;
        };
        const roots = scripts.map(([entity, object]) => {
            const lost = [];
            return { entity, fields: fields(object, (key) => key === "entity" || key === "world", lost), lost };
        });
        const unknown = new Set();
        for (let i = 0; i < waiting.length; i++) {
            objects[numbers.get(waiting[i])] = describe(waiting[i]);
            const name = objects[numbers.get(waiting[i])].unknown;
            if (name) unknown.add(name);
        }
        for (const name of unknown) log(1, `Save: objects of the class ${name} are saved as plain ones: export the class, so that it is found again`);
        return JSON.stringify({ roots, objects });
    }

    function load(scripts, text) {
        const { roots, objects } = JSON.parse(text), entities = new Map(scripts.map((script) => [script[0], script]));
        const read = (value) => {
            if (!Array.isArray(value)) return value;
            switch (value[0]) {
                case "n": return Number(value[1]);
                case "b": return BigInt(value[1]);
                case "w": return world;
                case "i": return entities.has(value[1]) ? entities.get(value[1])[1] : undefined;
                case "p": return goTo(value[1]);
                case "o": return made[value[1]];
                case "v": {
                    try { return value[2].split(".").slice(1).reduce((at, key) => at[key], world.get(value[1], value[2].split(".")[0])); } catch (e) { return undefined; }
                }
            }
            return undefined;
        };
        const set = (object, list) => {
            for (const [key, value] of list) Object.defineProperty(object, key, { value: read(value), writable: true, enumerable: true, configurable: true });
        };
        const made = objects.map((o) => {
            switch (o.kind) {
                case "engine": return shared.load(o.number);
                case "Array": return [];
                case "Date": return new Date(o.data[0]);
                case "RegExp": return new RegExp(o.data[0], o.data[1]);
                case "Map": return new Map();
                case "Set": return new Set();
                case "ArrayBuffer": return new Uint8Array(o.data).buffer;
                case "Object": {
                    const maker = o.made_by && goTo(o.made_by);
                    return Object.create(o.bare ? null : (maker && maker.prototype) || Object.prototype);
                }
                default: return globalThis[o.kind].from(o.data, read);
            }
        });
        objects.forEach((o, i) => {
            if (o.kind === "Array") for (const value of o.data) made[i].push(read(value));
            if (o.kind === "Map") for (const [key, value] of o.data) made[i].set(read(key), read(value));
            if (o.kind === "Set") for (const value of o.data) made[i].add(read(value));
            if (o.fields) set(made[i], o.fields);
        });
        for (const root of roots) {
            const script = entities.get(root.entity);
            if (!script) continue;
            const object = script[1], saved = new Set(root.fields.map(([key]) => key));
            // What it was made with goes, but not functions: those of a class are made with each object
            for (const key of Object.keys(object))
                if (key !== "entity" && key !== "world" && !saved.has(key) && !root.lost.includes(key)) delete object[key];
            set(object, root.fields);
            const gone = root.lost.filter((key) => object[key] === undefined);
            if (gone.length && typeof object.on_loaded !== "function")
                log(1, `Load: ${script[2]}: ${gone.slice(0, 4).join(", ")} cannot be saved (a function, a promise). Give the script an on_loaded that sets it up again`);
        }
    }
    return { save, load };
})
