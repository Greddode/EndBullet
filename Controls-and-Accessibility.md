# Controls and Accessibility

Ask about **actions**, not keys, and the player can change what each action is.

## Actions

Built in (the CharacterController's `player_input` uses them):

| Action | Keys | Gamepad |
|---|---|---|
| `move_forward`, `move_back`, `move_left`, `move_right` | WASD, arrows | Left stick |
| `run` | Shift | Left stick click |
| `jump` | Space | A |

Add your own once, at start. Each has three slots: two for keyboard or mouse, one for the gamepad (0 leaves one empty).

```lua
Input.AddAction("fire", Bind.MOUSE_LEFT, Key.F, Bind.PAD_RB)

if Input.ActionPressed("fire") then ... end     -- went down this frame
if Input.ActionDown("fire") then ... end        -- held
local x = Input.ActionValue("move_right")       -- 0..1, part way on a stick
```

Keys are `Key.W` and so on. `Bind` has `MOUSE_LEFT/RIGHT/MIDDLE`, `PAD_A/B/X/Y/LB/RB/LT/RT/START/BACK/UP/DOWN/LEFT/RIGHT/LSTICK/RSTICK`
and `LEFT_STICK_UP/DOWN/LEFT/RIGHT` (and `RIGHT_STICK_...`).

## A rebinding screen

```lua
Input.StartRebind("fire", 0)     -- the next key or button goes into slot 0; Esc or pad Start cancels
Input.Rebinding()                -- still waiting?
Input.CodeName(Input.Binding("fire", 0))    -- "Left mouse", "F", "Pad RB", "-"
Input.Conflict("fire", code)     -- another action using that code, or ""
Input.Rebind("fire", 0, Key.G)   -- set it yourself
Input.ResetBindings()
for i = 0, Input.ActionCount() - 1 do print(Input.ActionName(i)) end
```

While a rebind waits, the game and the UI get no input.

## Options

| Call | Effect |
|---|---|
| `Input.SetToggle("run", true)` | Press once to start, again to stop |
| `Input.SetLookSensitivity(1.5)` | 0.1 to 5 times; mouse, right stick and FollowCamera |
| `Input.SetLookInvertY(true)` | Inverted up and down |
| `Accessibility.SetTextScale(1.25)` | All UI text, 0.75 to 1.75 |
| `Accessibility.SetHighContrast(true)` | Every UI in black, white and yellow |
| `Accessibility.SetReduceMotion(true)` | Tweens jump to their end. Check `Accessibility.ReduceMotion()` before screen shake |
| `Accessibility.Reset()` | All options above except bindings and toggles |

Volumes are on the [[Audio]] page. Everything is saved for you (`controls.cfg`, next to the audio settings; in the editor,
in the project's `.saves` folder).

Very large text can overflow a fixed-size widget, so leave room or turn on Label `wrap`.

The Third Person template has a complete menu in `assets/scripts/options.lua` (F1 or pad Start).
