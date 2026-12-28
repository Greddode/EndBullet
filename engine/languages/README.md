# Script languages

Lua is part of the engine. Every other language is a library of its own, `ebscript_<id>`, built from a
folder here into `build/runtimes`, which the packages put next to the editor. It is loaded when a game
runs the first file of that language, and Export copies it (with its license) only into games that have
such files. A game of Lua scripts neither loads nor ships any of this.

| Folder | Files | Library | Built on |
|---|---|---|---|
| `js` | `.js` `.mjs` | `ebscript_js` | [QuickJS-ng](https://github.com/quickjs-ng/quickjs) 0.18.0, MIT (`engine/third_party/quickjs`) |
| `py` | `.py` | `ebscript_py` | [pocketpy](https://github.com/pocketpy/pocketpy) 2.2.1, MIT (`engine/third_party/pocketpy`) |

Compiled languages have no runtime. A build makes all of a project's scripts in such a language into one library,
`<project>/build/native/ebnative_<id>`, which the engine loads itself; see "Compiled languages" below.

| Folder | Files | What the build uses (`build/runtimes/<folder>`) |
|---|---|---|
| `cpp` | `.cpp` `.cc` `.cxx` | `endbullet.hpp`, `endbullet.cpp`, the generated `endbullet_api.*`, `endbullet.cmake` |
| `rust` | `.rs` | the crate `endbullet`: `src/*.rs`, the generated `endbullet_api.rs` |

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

`ScriptLanguage.save` and `load` are for saved games (docs/parking-levels.md): what all the instances of a level hold goes in one
piece, so that what they share stays shared. Data is written, functions are not, and scripts add those again in `on_loaded`. An
object of the engine is handed over with `Content._keep_object` and comes back with `Content._kept_object`. Lua's part is
`engine/src/scripting/script_state.c`.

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
- `py_state.c`: saved games, with the part in `prelude.py`
- `prelude.py`: `EntityScript` and the methods of the engine's tables

What differs from Lua, on purpose: lists count from 0, "nothing" is `None`, several results are a tuple, engine
functions take their parameters by name too (`Physics.raycast(origin, direction, max_distance=5)`), vectors
calculate, and a field a component does not have is an error. An entity script is the one class in a file that
extends `EntityScript`, or functions such as `update(self, dt)`.

pocketpy is a small Python 3 made for games. It has no pip packages and no files or network, and a few parts of the
language are missing: `finally` and `else` after `try`, generator expressions (a list comprehension does), more than
one base class, classes inside classes or functions, `nonlocal`, `async`, and integers beyond 64 bits. Changes to it are listed in `third_party/pocketpy/README.endbullet.md`.

## Compiled languages

- `eb_native.h` is the contract: a C ABI like `ScriptHost`'s, and `EbModule`, which the library exports as `EbNative_Open`.
- `engine/src/scripting/script_native.c` loads the library, makes entities' objects, and swaps the library when a new
  build is there while the game runs. The fields a script names (`EB_KEEP`, `keep!`) go over to the new code; `reload` is
  called if the script has it, else `start` again. It works on a copy, so that the build can write the next one.
- `editor/script/native_scripts.c` writes `native/CMakeLists.txt` and `native/Cargo.toml` (the project's own to change from then on) and
  `build/native/generated`, builds in the background when a file is saved, and gives each file its compile errors.
- `editor/script/native_types.c` writes the game's components as structs. The first use of each checks its size.
- A crash in compiled code ends the program it runs in, so the editor plays such projects in a process of its own
  (`editor/app/play_process.c`). Opening a project never builds anything: building runs its CMake files
  and build scripts.

### C++

- `endbullet.hpp`: values, vectors, `world`, `EntityScript`, `EB_ENTITY_SCRIPT`
- `endbullet.cpp`: the border: values there and back, held functions, errors as exceptions
- `endbullet_api.hpp` and `.cpp`, generated by `engine/tools/bindgen/manifest_cpp.c`: every function with its types

What differs from Lua, on purpose: lists count from 0, "nothing" is `std::optional` or `nullptr`, several results are a
`std::tuple`, a refused call throws `eb::Error`, and components are the game's memory itself (`world.get<Transform>(e)`).
Limits on memory and instructions do not hold for compiled code.

### Rust

- `lib.rs`: the crate, its prelude and macros (`entity_script!`, `keep!`, `table!`, `log!`)
- `host.rs`: the border: what can be given and taken, functions and objects of the engine, panics, the module
- `script.rs`: `Entity`, `world`, components, and entity scripts
- `value.rs`, `math.rs`: `Value`, `Object`, `Function`; vectors. `ffi.rs` is `eb_native.h` in Rust: change both.
- `endbullet_api.rs`, generated by `engine/tools/bindgen/manifest_rust.c`

The editor copies the crate into the project's `build/native/generated`, because the components are a part of it, and writes
`scripts.rs` with a `mod` for each file: `assets/scripts/spin.rs` is `crate::scripts::spin`.

What differs from Lua, on purpose: lists count from 0, what may be missing is an `Option`, several results are a tuple, and a
refused call panics (`attempt` makes a `Result` of it). `world.get::<Transform>(e)` gives a `Comp`, which looks the component
up each time it is used, so it never dangles. An event handler reaches its script through `with_script`. While a script runs,
further calls to it wait until it is done.

## Adding a language

1. A folder here with a `CMakeLists.txt` that builds `ebscript_<id>` into `${CMAKE_BINARY_DIR}/runtimes`,
   with `ebscript_<id>-license.txt` next to it.
2. A library that exports `EbScript_Open` and hides every other symbol.
3. A line in the table of `engine/src/scripting/script_runtime.c` (name, id, extensions).
4. The extensions where the editor lists scripts (`SCRIPT_FILES` in `editor/script/script_edit.c`).
5. A test like `engine/tests/test_script_js.c`, and the export test's list of runtimes.
