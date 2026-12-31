# Change tracking and component events

Two ways to react to what happens to components without looking at everything every frame.

## Change stamps

Every component stores the world tick at which it was **added** and at which it was last **written**. A system keeps one number of its own, `last`, and asks the world what is new since its previous scan:

```c
static uint32_t last;                                       // starts at 0: the first scan sees everything
uint32_t since = World_ChangeScan(world, &last);
ComponentId ids[] = { transform_id, nav_agent_id };
for (Query q = World_QueryChanged(world, ids, 2, 0, since); Query_Next(&q); ) {
    // only entities whose Transform (term 0) was added or written since the last scan
}
```

- `World_QueryChanged(world, ids, count, term, since)` skips entities whose component in position `term` of `ids` is not newer than `since`. `World_QueryAdded` does the same for components that were only just added.
- `World_AddedSince` and `World_ChangedSince` ask about one entity.
- A scan moves the world's tick on, so it is exact however many systems scan and in whatever order. No call once a frame is needed. Scans belong on the main thread.
- An entity that comes back from parking counts as added.

### Who writes stamps

Adding a component stamps it. A **write** is known only when the writer says so, because components are plain structs:

- `World_Touch(world, entity, id)` stamps the write. It is safe inside `World_QueryParallel` for the entity being visited. `Query_Touch(&q, term)` does the same for the current entity of a loop.
- `World_Modified(world, entity, id)` stamps the write and also tells the `WORLD_ON_SET` observers. Main thread only.

Already done by the engine: writes through Lua component views (`t.position.x = 4`), the editor's inspector, and undo and redo of those edits. Game code in C that changes a component other systems watch should call one of the two.

## Events

```c
static void on_agent_added(World *world, Entity e, ComponentId c, WorldEvent ev, void *user) { /* ... */ }
int id = World_Observe(world, nav_agent_id, WORLD_ON_ADD, on_agent_added, NULL);
World_Unobserve(world, id);
```

- `WORLD_ON_ADD` runs when a component is newly added, after it exists with its default value. Adding one an entity already has sends nothing.
- `WORLD_ON_REMOVE` runs while the component can still be read: when it is removed, and when its entity is destroyed.
- `WORLD_ON_SET` runs from `World_Modified`.
- Pass `COMPONENT_NONE` to hear every component type.
- An observer may add or remove components, or remove itself. Observers added during an event hear the next one.
- `World_Clear`, `World_Clone` and parking send no events. Observers are not copied to a clone.
- With no observers the cost is one integer test.

Events suit things that happen now and then (a unit is created, a building is removed). For work that happens every frame, scan for changes instead.
