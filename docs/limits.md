# Limits

What the engine still counts in fixed numbers, and why. Lists that only grow with the game (triggers, touches, UI children, navigation tiles, sounds, localisation keys, data widgets, custom shaders in a frame) have no limit other than memory.

## Fixed on purpose

| What | Limit | Why |
| --- | --- | --- |
| Lights drawn at once | 1024 | The lighting data is one array on the graphics card. |
| Images in one draw | 16, 14 samplers | Graphics card limit; the shadow maps share one sampler. |
| Sounds playing at once | 48 voices | The quietest one-shot is taken over when all are busy; looping and entity-owned sounds are not. |
| Spline points | 64 per `Spline` | The points live inside the component. Use several splines for a longer road. Adding a 65th logs a warning. |
| Terrain decals | 64 per terrain | They are passed to the terrain shader as an array. More are logged and not drawn. |
| World-cell layers | 16 | One per `WorldCells` component. More are logged and ignored. |
| Voxel worlds at once | 8 | Each runs its own streaming. |
| Grass tufts in a cell | 2048 | A density limit: it keeps one cell from costing a frame. A warning is logged once when a cell wants more. |
| Grass fields kept | 24 | A cache: the least recently seen is rebuilt when needed. |
| Table columns | 64 | A `DataTable` is a table, not a sheet. More are logged once and not shown. |
| Languages in a text table | 16 | |
| Agent path | 32 points | An agent asks again when it reaches the end, so a long way is walked in steps. |

## Guards against bad files

Nesting depth of JSON, the size of a save file or a network message, and the like stop a corrupt or hostile file from using all the memory. They are far above anything a game makes.
