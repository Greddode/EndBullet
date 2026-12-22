# The script API, written down

Everything a script can call is listed in one place, whatever language the script is in. The
build puts two sources together into `build/engine/generated/api.json` (and, for the other languages,
`script_api.h` and the types for code editors, `endbullet.d.ts` and `endbullet.pyi`):

- **C functions marked `EB_SCRIPT`** in `engine/include/engine/*.h` (see `script_bind.h`). They
  need nothing here: the generator reads them, with the comment next to them, from the header.
- **The `*.api` files in this folder**, for the functions written by hand against the Lua state
  and the ones written in Lua (`engine/lua/*.lua`).

`test_script_api` starts a real game runtime and compares it with the list. A function that
scripts can call but the list lacks, or the reverse, fails the test. **When you add a function
to a Lua table by hand, add its line here in the same commit.** One file per subject, so that
two branches rarely touch the same one. New `.api` files are picked up by themselves.

## Format

One entry per line. `//` starts a comment; at the end of an entry it is the entry's
documentation. A line that starts with `//` just above an entry, with no blank line between,
is part of its documentation too.

```
module Physics                      // functions scripts call as Physics.name
raycast(origin: vector3, direction: vector3, max_distance?: number, options?: QueryOptions): RayHit?
overlap(shape: Shape, options?: QueryOptions): (entity[], boolean?)     // two results

class Inventory                     // an object: scripts call its functions on it (inv:add in Lua, inv.add in JavaScript and Python)
field money: number
add(item: string, count: integer): integer

record QueryOptions                 // a plain table with these fields
field mask?: integer

global                              // functions and values with no table around them
field world: World
vector3(x?: number, y?: number, z?: number): vector3

constants Mouse: LEFT RIGHT MIDDLE  // integers in a table

hooks                               // functions an entity's script may have; the engine calls them
update(dt: number)

events                              // names on the Events bus and what their handlers are given
collision(first: entity, second: entity)
```

An entry belongs to the last `module`, `class`, `record`, `global`, `hooks` or `events` line
above it. A module may be continued in another file (`Save` is in `save.api` and `content.api`).

Types: `boolean integer number string entity vector2 vector3 vector4 quaternion color ray table
any function`, the name of a `class`, `record` or exported C enum, a quoted text (`"turn"`),
`T[]` for an array, `A | B`, `T?` for "or nothing", `function(a: T): R` for a callback, and
`table<T>` for names to `T`, and `object` for a table that other languages get live, not as a copy. `name?:` marks a parameter that can be left out, `...: T` any
number of them. A result that can be missing is `T?`.

Names that start with `_` are private to the engine and are not listed.
