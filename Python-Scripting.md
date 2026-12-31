# Python scripting

Scripts can be Python files (`.py`) as well as Lua and JavaScript. All have the same functions, and one game can
mix them. Everything in [[Lua Scripting]] and the [[Lua API Reference]] applies; this page is about what looks
different.

## A script

In the Files panel choose **New Python script**, or pick it under **New** on a Script component.

```python
# assets/scripts/spin.py
class Spin(EntityScript):
    speed = 2

    def start(self):
        print("hello from", world.name(self.entity))

    def update(self, dt):
        t = world.get(self.entity, "Transform")
        t.position.y += self.speed * dt
```

A file has one class that extends `EntityScript`. Each entity gets its own object, with `self.entity` and
`self.world`. The functions the engine calls are the same as in Lua: `start`, `update`, `stop`, `reload` and the
`on_...` events. A small script can be functions alone:

```python
def update(self, dt):
    world.get(self.entity, "Transform").position.x += dt
```

Save the file while the game plays and it is loaded again; each entity keeps its values. If the new version has a
mistake, the old one goes on.

## Coming from Lua

| Lua | Python |
|---|---|
| `world:get(e, "Transform")` | `world.get(e, "Transform")` |
| `world:add(e, "Spin", { speed = 2 })` | `world.add(e, "Spin", speed=2)` |
| `nil` | `None` |
| lists count from 1 | lists count from 0 |
| `local ok, why = shop:buy(...)` | `ok, why = shop.buy(...)` |
| `for e, t in world:each("Transform") do` | `for e, t in world.each("Transform"):` |
| `Physics.raycast(a, b, 10, { mask = 1 })` | `Physics.raycast(a, b, max_distance=10, options={"mask": 1})` |
| `require` | `from lib.sums import add` |

The engine's names (`world`, `Physics`, `Input`, `vector3`, ...) are there without an import.

`Lua.name` reaches what your Lua scripts define: `Lua.score = 5`, `Lua.give_reward(e)`. Plain tables and lists are
copied on the way; components, inventories and other objects are not. A table with names comes back as a dict whose
values are attributes too: `hit.entity` or `hit["entity"]`.

## Vectors

Vectors calculate, and a component's vector changes in place:

```python
t.position += vector3(1, 0, 0) * speed * dt
distance = t.position.distance(target)
direction = (target - t.position).normalized()
x, y, z = t.position
```

They have `length()`, `normalized()`, `dot()`, `distance()`, `lerp()` and `copy()`, and `Vector3` has `cross()`. A
quaternion times a vector turns it. Use `t.position.copy()` to remember a position: `t.position` itself follows
the entity.

## Imports

`import lib.sums` and `from lib.sums import add` read `lib/sums.py` from the project's folder, or from the folder of
the script that imports it. `from .sums import add` reads a file next to it. A changed file is loaded again together
with the scripts that import it. If you move a script, fix its imports by hand.

## What this Python has

It is a small Python 3 made for games (pocketpy). `math`, `random`, `json`, `collections`, `dataclasses`,
`functools`, `enum`, `time`, `datetime`, `typing`, `heapq`, `bisect`, `operator` and `base64` are there; `re`,
`itertools`, `string` and `copy` are not. There are no pip packages, and no files or network: use `Save` and
`Network`. These parts of the language are missing:

- `finally`, and `else` after `try`
- generator expressions: write a list, `sum([x for x in values])`
- more than one base class
- classes inside a class or a function, and `nonlocal`
- `async` and `await`
- integers beyond 64 bits

## Completion in VS Code

When a project has a Python file, the editor writes `endbullet.pyi` and `__builtins__.pyi` into its folder. Open the
folder in VS Code with the Python extension and it completes every function and component, your game's own too, shows
the documentation and marks mistakes.

## Exporting

Export adds the Python runtime only to games that have Python files.
