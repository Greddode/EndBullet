# JavaScript scripting

Scripts can be JavaScript files (`.js` or `.mjs`) as well as Lua. Both have the same functions, and one
game can use both. Everything in [[Lua Scripting]] and the [[Lua API Reference]] applies; this page is
about what looks different.

## A script

In the Files panel choose **New JavaScript script**, or pick it under **New** on a Script component.

```js
// assets/scripts/spin.js
export default class Spin extends EntityScript {
    speed = 2;

    start() {
        print("hello from", world.name(this.entity));
    }

    /** @param {number} dt seconds since the last frame */
    update(dt) {
        const t = world.get(this.entity, "Transform");
        t.position.y += this.speed * dt;
    }
}
```

Each entity gets its own object, with `this.entity` and `this.world`. The functions the engine calls are
the same as in Lua: `start`, `update`, `stop`, `reload` and the `on_...` events. Instead of a class a file can
export an object (`export default { update(dt) { } }`) or plain functions.

Save the file while the game plays and it is loaded again; each entity keeps its values.

## Coming from Lua

| Lua | JavaScript |
|---|---|
| `world:get(e, "Transform")` | `world.get(e, "Transform")` |
| `nil` | `undefined` |
| lists count from 1 | lists count from 0 |
| `local ok, why = shop:buy(...)` | `const [ok, why] = shop.buy(...)` |
| `for e, t in world:each("Transform") do` | `for (const [e, t] of world.each("Transform"))` |
| `require` | `import { add } from "./lib/sums.js"` |

Imports start with `./` or `../`, or from the project's folder. A changed file is loaded again together
with the scripts that import it. If you move a script to another folder, fix its `./` imports by hand.

`Lua.name` reaches what your Lua scripts define: `Lua.score = 5`, `Lua.give_reward(e)`. Functions and plain
tables can go either way. Plain tables and lists are copied; components, inventories and other objects are not.

There are no browser or Node functions such as `fetch` or `setTimeout`. Use `Clock.schedule` for timers.

## Completion in VS Code

When a project has a JavaScript file, the editor writes two files into its folder:

- `endbullet.d.ts` describes every engine function and every component, your game's own too. It is kept up to date.
- `jsconfig.json` makes VS Code use it. It is only written if there is none, so you can change it.

Open the project's folder in VS Code and it completes names, shows the documentation and marks mistakes.

## Exporting

Export adds the JavaScript runtime (about 1.2 MB) only to games that have JavaScript files.
