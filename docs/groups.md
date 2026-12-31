# Groups

A **Groups** component holds the names an entity belongs to, such as `enemy flying`: separated by spaces or commas, up to 95 characters in all. A name is compared whole and is case sensitive. Add the component in the Inspector and type the names, or change them from a script.

| Script | C | What it does |
|---|---|---|
| `Groups.Has(entity, name)` | `Groups_Has` | is the entity in the group? |
| `Groups.Add(entity, name)` | `Groups_Add` | puts it in (adds the component if needed); false if it was in already or the names no longer fit |
| `Groups.Remove(entity, name)` | `Groups_Remove` | takes it out |
| `Groups.Count(name)` | `Groups_Count` | how many entities are in the group |
| `Groups.Nth(name, n)` | `Groups_Nth` | the n-th entity (from 1) in the group; nothing past the last |

To act on every member:

```lua
for i = 1, Groups.Count("enemy") do
    local e = Groups.Nth("enemy", i)
    -- ...
end
```

The order of members is not defined and may change when entities come and go, so do not keep an index between frames. Adding and removing names counts as a write for the change stamps (see change-tracking.md), so a system can notice who joined a group with `World_QueryChanged`.
