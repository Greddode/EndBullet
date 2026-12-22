// The part of the runtime that is written in JavaScript. Runs once, before any script.
// log(level, text): 0 info, 1 warning, 2 error.
(function (log) {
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
})
