# Script languages

Lua is part of the engine. Every other language is a library of its own, `ebscript_<id>`, built from a
folder here into `build/runtimes`, which the packages put next to the editor. It is loaded when a game
runs the first file of that language, and Export copies it (with its license) only into games that have
such files. A game of Lua scripts neither loads nor ships any of this.

| Folder | Files | Library | Built on |
|---|---|---|---|
| `js` | `.js` `.mjs` | `ebscript_js` | [QuickJS-ng](https://github.com/quickjs-ng/quickjs) 0.18.0, MIT (`engine/third_party/quickjs`) |
| `py` | `.py` | `ebscript_py` | [pocketpy](https://github.com/pocketpy/pocketpy) 2.2.1, MIT (`engine/third_party/pocketpy`) |

## How it fits together

`engine/include/engine/script_language.h` is the whole contract:

- `ScriptLanguage` is what a language does for the engine: run a file, make an entity's object, call its
  `start` and `update`, load a changed file again, check syntax, count its memory.
- `ScriptHost` is what the engine does for a language. The library does not link to the engine, it is
  handed this table: read a file, call an engine function, read and write components, hold callbacks.

A language sees everything Lua sees. Engine functions, tables made in Lua and the game's own C bindings
are reached through the host by value: numbers, text and plain tables are copied, objects (`Inventory`,
a content definition) and components stay live. So a function added for Lua works in every language, and
`engine/api` describes it once. `script_api.h`, generated from there, says which globals to offer.

## JavaScript

- `js.c`: modules and imports, entity scripts, hot reload, limits, errors
- `js_values.c`: values and calls across the border
- `js_views.c`: components, in place
- `prelude.js`: `print`, `console`, vectors, `EntityScript`

What differs from Lua, on purpose: lists count from 0, "nothing" is `undefined`, a function with several
results gives an array, methods are called with a dot, and files are ES modules (`import`, not `require`).
There is no Node or browser API: no `fetch`, `setTimeout` (use `Clock.schedule`) or npm packages that need them.

Both engine-side limits hold (memory, and instructions for each call), and errors read
`file.js:line: message` as Lua's do.

## Python

- `py.c`: entity scripts, limits, errors
- `py_modules.c`: imports, hot reload, and going back when a new version fails
- `py_values.c`: values and calls across the border
- `py_vectors.c`: `Vector2` to `Color`, values of their own or a component's in place
- `py_views.c`: components and the world
- `prelude.py`: `EntityScript` and the methods of the engine's tables

What differs from Lua, on purpose: lists count from 0, "nothing" is `None`, several results are a tuple, engine
functions take their parameters by name too (`Physics.raycast(origin, direction, max_distance=5)`), vectors
calculate, and a field a component does not have is an error. An entity script is the one class in a file that
extends `EntityScript`, or functions such as `update(self, dt)`.

pocketpy is a small Python 3 made for games. It has no pip packages and no files or network, and a few parts of the
language are missing: `finally` and `else` after `try`, generator expressions (a list comprehension does), more than
one base class, classes inside classes or functions, `nonlocal`, `async`, and integers beyond 64 bits. Changes to it are listed in `third_party/pocketpy/README.endbullet.md`.

## Adding a language

1. A folder here with a `CMakeLists.txt` that builds `ebscript_<id>` into `${CMAKE_BINARY_DIR}/runtimes`,
   with `ebscript_<id>-license.txt` next to it.
2. A library that exports `EbScript_Open` and hides every other symbol.
3. A line in the table of `engine/src/scripting/script_runtime.c` (name, id, extensions).
4. The extensions where the editor lists scripts (`SCRIPT_FILES` in `editor/script/script_edit.c`).
5. A test like `engine/tests/test_script_js.c`, and the export test's list of runtimes.
