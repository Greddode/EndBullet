# Parking a level

`Level.load(path, { park = "key" })` runs another level and keeps the one being left: its entities (except the `keep` ones), its terrain and its
navigation mesh, blocked cells included. `Level.resume("key")` drops the running level and brings the parked one back, both at the start of the next frame.

```lua
-- from the map into a battle and back
Level.load("battle.scene", { park = "map", keep = { player } })
-- ... later, when the battle ends:
Level.resume("map", { keep = { player } })
```

Pass `park` to `Level.resume` as well to swap two levels. `Level.parked()` returns the keys (at most 8) and `Level.discard(key)` frees one.

What to know: the parked entities are written out and made again, so their handles change when they come back and their scripts stop and start
again. Components are exactly as they were. `Content.data()` values and world cells are not carried. `level.loaded` is emitted again on resume.
