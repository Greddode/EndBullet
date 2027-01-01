# Graphics quality

Make a scene the way it should look on a good computer. The quality level then leaves things out on weaker ones, without changing the scene.

There are four levels: **Low**, **Medium**, **High** and **Ultra**. Open the Project panel > **Graphics quality** to choose which one new players start with on Windows and on Linux, and to edit what each level means. Tick **Show this level in the view** to see it on your scene. The settings are kept in `assets/quality.json`; a project without that file starts at Ultra, which leaves nothing out.

| Setting | What it does |
| --- | --- |
| `render_scale` | The 3D picture is drawn at this part of the window's width and height and then stretched. The UI stays sharp. This helps a slow graphics card most |
| `shadow_size` | Pixels across each of the sun's shadow maps (512 to 4096) |
| `shadow_cascades` | At most this many of the Light's cascades. 0: the sun casts no shadow |
| `shadow_distance` | Times the Light's own |
| `texture_size` | Pictures of materials are shown at this many pixels across at most. 0: no limit. Halving it takes a quarter of the graphics memory |
| `texture_streaming` | On by default. A large picture is loaded only as sharp as what shows it needs (how many pixels across it is on the screen, and how often the picture repeats) and smaller again when that goes away. See `docs/texture-streaming.md` |
| `texture_budget` | Megabytes of picture memory that streaming keeps to: the largest and the farthest pictures are made smaller first. 0: no limit |
| `texture_filter` | How sharp pictures stay on ground and walls seen at a slant (1 to 16) |
| `grass` | This share of the tufts of `Grass` (0 to 1) |
| `lamp_shadows` | Shadow maps for lamps: a spot light takes one, a point light six. 0: none |
| `draw_distance` | Times the distances where models vanish or get simpler |
| `relief` | Materials' height maps |
| `bloom`, `occlusion`, `screen_reflections`, `sun_rays`, `focus`, `motion_blur`, `mist`, `flares` | Whether a `PostFx` may use them. A level never switches on what the scene does not |
| `antialiasing` | Smooth edges in a scene with a `PostFx`. 0: none, 1: at most Edges, 2: Temporal too |

## In the game's options menu

```lua
Quality.SetLevel("Medium")              -- "Low", "Medium", "High" or "Ultra"
print(Quality.Level())                  -- "Custom" once a setting was changed by itself
Quality.Set("render_scale", 0.75)       -- one setting; 0 or 1 for the switches
Quality.Set("motion_blur", 0)
Quality.Get("shadow_size")
Quality.Reset()                         -- the level this computer starts with
```

The player's choice is kept in `graphics.cfg`, beside the key bindings. The Third Person template's options menu (F1) has a Graphics button and a resolution slider.

A game with drawing code of its own needs `PostFx_Begin` and `PostFx_End` around it for `render_scale` to work (the templates have them). For C: `quality.h`; `Quality_Now()` says what is in force, for your own effects.
