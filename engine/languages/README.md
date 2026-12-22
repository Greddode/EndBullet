# Script languages

Lua is part of the engine. Every other language is a library of its own, `ebscript_<id>`, built from a
folder here into `build/runtimes`, which the packages put next to the editor. It is loaded when a game
runs the first file of that language, and Export copies it (with its license) only into games that have
such files. A game of Lua scripts neither loads nor ships any of this.

| Folder | Files | Library | Built on |
|---|---|---|---|
| `js` | `.js` `.mjs` | `ebscript_js` | [QuickJS-ng](https://github.com/quickjs-ng/quickjs) 0.18.0, MIT (`engine/third_party/quickjs`) |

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

## Adding a language

1. A folder here with a `CMakeLists.txt` that builds `ebscript_<id>` into `${CMAKE_BINARY_DIR}/runtimes`,
   with `ebscript_<id>-license.txt` next to it.
2. A library that exports `EbScript_Open` and hides every other symbol.
3. A line in the table of `engine/src/scripting/script_runtime.c` (name, id, extensions).
4. The extensions where the editor lists scripts (`SCRIPT_FILES` in `editor/script/script_edit.c`).
5. A test like `engine/tests/test_script_js.c`, and the export test's list of runtimes.
