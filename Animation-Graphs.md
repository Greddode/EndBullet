# Animation Graphs

An animation graph (`.animgraph`) is a state machine drawn in the same node canvas as visual scripts. It decides which clip an entity's **Animator** plays, so scripts only set parameters (`speed`, `grounded`, `attack`) instead of calling `Animator.Play` everywhere.

## Setting one up

1. Files panel: right-click, **New animation graph**. It opens in the **Graph** panel.
2. Add states (right-click the canvas): **State** plays one clip; **Blend** mixes two clips by a parameter.
3. Link states: drag from a state's right pin to another state's left pin. That link is a **transition**; select it to edit it in the side column.
4. Add **parameters** in the side column (float, bool, trigger).
5. On the entity add an **Animator** (with its Model) and an **AnimGraph** component naming the `.animgraph`.

The graph runs in Play mode (and in exported games) before the Animator advances.

## Nodes

| Node | |
|---|---|
| **Entry** | link it to the first state |
| **State** | `name`, `clip` (the model's clip name), `speed`, `loop` |
| **Blend** | `clip_a`, `clip_b`, `param`, `min`, `max`: at `min` it is all `clip_a`, at `max` all `clip_b` |
| **Any state** | its links start from every state (hits, deaths) |

A Blend state holds the Animator's crossfade at the weight, so it mixes exactly two clips; leaving it to another clip fades from `clip_b`.

## Transitions

Each transition has:

- **When**: terms joined with `&` (or `and`, or a comma); it fires when all hold.
  `speed > 0.1 & grounded`, `!attacking`, `health <= 0`, `attack`. Compare a parameter with `>`, `<`, `>=`, `<=`, `==`, `!=` and a number or true/false; a bare name is true when the bool or trigger is set.
- **Fade**: crossfade seconds (default 0.2).
- **After**: seconds the state must have played first. An empty *When* with *After* is a one-shot clip that returns to idle.

Transitions are tried in the order they were drawn; the first that holds wins. A **trigger** is cleared when a transition that names it fires.

## Lua

```lua
AnimationGraph.SetFloat(self.entity, "speed", 4.2)
AnimationGraph.SetBool(self.entity, "grounded", true)
AnimationGraph.Trigger(self.entity, "attack")
print(AnimationGraph.State(self.entity), AnimationGraph.GetFloat(self.entity, "speed"))
```

They work once the graph has started (the first frame in Play). The same calls exist as nodes in visual scripts.

## Notes

- The state, time and parameter values live in the `AnimGraph` component and are not saved in scenes.
- Entities with no Animator are ignored. A transition whose condition names an unknown parameter is skipped and logged.
- Editing and saving the `.animgraph` while playing reloads it (within half a second).
