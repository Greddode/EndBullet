# C++ scripting

Scripts can be C++ files (`.cpp`), next to Lua, JavaScript and Python in the same game. They have the same functions,
run as fast as the engine itself, and suit the parts of a game that calculate a lot. Everything in [[Lua Scripting]]
applies; this page is about what looks different.

## What you need

A C++ 20 compiler and CMake. In the editor, **Edit > Settings > Build tools** shows whether they were found. On Windows
press **Get CMake + compiler** there (or pick them in the installer; Visual Studio works too). On Linux the same place has
the command that installs them.

## A script

In the Files panel choose **New C++ script**, or pick it under **New** on a Script component.

```cpp
// assets/scripts/spin.cpp
#include <endbullet.hpp>
using namespace eb;

struct Spin : EntityScript {
    float speed = 2;

    void start() override { print("hello from", world.name(entity)); }
    void update(double dt) override {
        world.get<Transform>(entity)->position.y += speed * float(dt);
    }
    EB_KEEP(speed)
};
EB_ENTITY_SCRIPT(Spin)
```

Each file has one script, and each class a name of its own. Every entity gets its own object, with its `entity`. The
functions the engine calls are those of Lua: `start`, `update`, `stop`, `reload` and the `on_...` events. Other `.cpp` and
`.hpp` files in `assets` are compiled along, so scripts can share code.

## Building and playing

Saving a file builds the scripts in the background, and so does Play when something changed. Compile errors appear in the
log and on the Script component, with a button that opens the line. Opening a project builds nothing until you press Play
or save a file.

A project with C++ scripts plays in a window of its own instead of in the viewport. If a script crashes, the
editor and your unsaved work stay.

When a build ends while the game runs, the game takes up the new code. The fields in `EB_KEEP(...)` keep their values
(numbers, `bool`, vectors, `std::string`, and `std::vector` of plain values); the others start afresh. Then `reload` is
called if the script has it, else `start`.

## Coming from Lua

| Lua | C++ |
|---|---|
| `world:get(e, "Transform")` | `world.get<Transform>(e)`, `nullptr` if there is none |
| `world:add(e, "Spin")` | `world.add<Spin>(e)` |
| `for e, t in world:each("Transform") do` | `for (auto [e, t] : world.each<Transform>())` |
| `nil` | an empty `std::optional`, or `nil` as a `Value` |
| lists count from 1 | lists count from 0 |
| `local ok, why = shop:buy(...)` | `auto [ok, why] = shop.buy(...)` |
| `{ mask = 1 }` | `{ .mask = 1 }` |
| `Events.on("door", function(e) ... end)` | `Events::on("door", [this](Entity e) { ... })` |
| `Physics.raycast(...)` | `Physics::raycast(...)` |
| `Inventory.new(4)` | `Inventory::new_(4)` (`new` is a word of C++) |

`Lua["score"]`, `Lua.set("score", 5)` and `Lua.call("give_reward", e)` reach what your Lua scripts define.

A component is the game's own memory. Do not keep the pointer from one frame to the next: components move when others
are added or removed.

## Mistakes

A call the engine refuses throws `eb::Error`. A script that lets an exception out stops, with the message in the log, until
the code is built again. There is no limit on memory or time as other languages have, and a wild pointer ends the
running game.

## Completion in VS Code and others

Open the project's folder after the first build. With the clangd extension, completion and errors work at once: the editor
writes a `.clangd` file. `native/CMakeLists.txt` is yours: add libraries or flags there.

## Exporting

Export builds the scripts and ships them as one library. The `.cpp` files stay out of the game.
