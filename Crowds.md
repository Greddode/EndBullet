# Crowds: squads, formations and avoidance

Give each `NavAgent` a `group` (a number above 0), a `radius` and a formation `slot`, then send the squad:

```lua
-- 25 soldiers in a block, five wide
for i, e in ipairs(soldiers) do
    local a = world:get(e, "NavAgent")
    a.group = 7
    a.radius = 0.3
    a.slot = vector2(((i - 1) % 5 - 2) * 0.6, -math.floor((i - 1) / 5) * 0.6)   -- x to the side, y ahead of the target
end
Navigation.set_group_target(7, vector3(40, 0, 12))
```

- **One search for the squad.** `Navigation.set_group_target(group, target)` makes one flow field from the target (every agent reads the way to go from
  where it stands) instead of a path each, then sends every agent to the target plus its slot. The squad faces the way it goes: from where it is now to
  the target. It returns how many agents it sent. The search counts against `Navigation.set_path_budget` like a path, so many squads sent in the
  same frame start over a few frames. When an obstacle moves the field is made again.
- **Slots.** `slot.x` is to the side of the squad's heading and `slot.y` ahead of the target (negative: behind). Near its slot an agent walks straight to it.
  `on_nav_arrived` fires for each agent as it reaches its own slot.
- **Avoidance.** An agent with a `radius` above 0 keeps that far from other agents with one, squad or not, whether walking or standing (a walker gives way
  more than a standing one). Pushes never take an agent off the mesh. Agents with a CharacterController are left to the physics. Without a radius nothing changes.
- **Threads.** `Navigation_FindPath` and `NavigationMesh_FindPath` can be called from several job threads at once.

Measured: 1,000 agents in 40 squads, crossing a 40 m field with a pillar in the middle, cost 1.6 ms a frame on a 2-core cloud machine (`test_navmesh`, `squads_cross_without_overlapping`).
At the pillar, where they squeeze past, two agents can get within half a radius of each other.
