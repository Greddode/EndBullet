# Moving to the clearer names

Short and abbreviated names are now spelled out. There are no aliases for the old
ones, so a project made before this change needs its scripts updated once.

## Lua

| Old | New |
| --- | --- |
| `vec2(...)`, `vec3(...)`, `vec4(...)` | `vector2(...)`, `vector3(...)`, `vector4(...)` |
| `quat(...)` | `quaternion(...)` |
| `Rng` | `Random` |
| `Nav` | `Navigation` |
| `AnimGraph.*` (functions) | `AnimationGraph.*` |
| `Noise.Fbm3` | `Noise.Fractal3` |
| `UI.tr` | `UI.translate` |
| `UI.nav_focus` | `UI.navigation_focus` |
| `Grid.def` | `Grid.definition` |
| `Grid.los` | `Grid.line_of_sight` |
| `rng` option of `Grid.generate` and `Pieces.generate` | `random` |

Component names (`AnimGraph`, `NavAgent`, `NavSurface`, `NavObstacle`), their
fields, and every file format are unchanged. Scenes and save games load as before.

### Update a project

Run this in the project folder. Commit or copy the project first.

```sh
find assets -name '*.lua' -exec sed -i -E \
  -e 's/\bvec([234])\b/vector\1/g' -e 's/\bquat\b/quaternion/g' \
  -e 's/\bRng\b/Random/g' -e 's/\bNav\./Navigation./g' \
  -e 's/\bAnimGraph\./AnimationGraph./g' -e 's/\bNoise\.Fbm3\b/Noise.Fractal3/g' \
  -e 's/\bUI\.tr\b/UI.translate/g' -e 's/\bUI\.nav_focus\b/UI.navigation_focus/g' \
  -e 's/\bGrid\.def\b/Grid.definition/g' -e 's/\bGrid\.los\b/Grid.line_of_sight/g' \
  {} +
```

Then look for an `rng =` option passed to `Grid.generate` or `Pieces.generate`
and rename it to `random =`.

### Visual scripts (`.vcode`)

Nodes that call an engine function store its name. Update them the same way:

```sh
find assets -name '*.vcode' -exec sed -i -E \
  -e 's/fn:Rng\./fn:Random./g' -e 's/fn:Nav\./fn:Navigation./g' \
  -e 's/fn:AnimGraph\./fn:AnimationGraph./g' -e 's/fn:Noise\.Fbm3/fn:Noise.Fractal3/g' \
  {} +
```

Engine function nodes also had a pin named `e`, which is now `entity`. Run this to
keep those wires and values:

```sh
python3 - <<'PY'
import glob, json
for path in glob.glob('assets/**/*.vcode', recursive=True):
    with open(path) as f:
        graph = json.load(f)
    calls = {n['id']: n for n in graph.get('nodes', []) if n.get('type', '').startswith('fn:')}
    for link in graph.get('links', []):
        for node, pin in (('from', 'from_pin'), ('to', 'to_pin')):
            if link.get(node) in calls and link.get(pin) == 'e':
                link[pin] = 'entity'
    for n in calls.values():
        if 'e' in n.get('props', {}):
            n['props']['entity'] = n['props'].pop('e')
    with open(path, 'w') as f:
        json.dump(graph, f, indent='\t')
PY
```

Then use Write Lua again so the generated `.lua` files match.

## C

| Old | New |
| --- | --- |
| `Rng`, `Rng_*` | `Random`, `Random_*` |
| `Nav_*`, `NavMesh`, `NavMesh_*` | `Navigation_*`, `NavigationMesh`, `NavigationMesh_*` |
| `NavState`, `NavBakeSettings` | `NavigationState`, `NavigationBakeSettings` |
| `AnimGraph_*` | `AnimationGraph_*` |
| `AnimModel`, `AnimModel_*` | `AnimationModel`, `AnimationModel_*` |
| `Noise_Fbm3` | `Noise_Fractal3` |
| `Prof_*`, `PROF_*` | `Profiler_*`, `PROFILE_*` |
| `AssetDB`, `AssetDeps` | `AssetDatabase`, `AssetDependencies` |
| `BJson`, `BJSON_*` | `BinaryJson`, `BINARY_JSON_*` |
| `CondVar` | `ConditionVariable` |
| `Vfs_*` | `VirtualFiles_*` |

Header file names are unchanged.

Short parameter and variable names are also spelled out (`w` to `world`, `e` to
`entity`, `t` to `terrain`, and so on). This does not change how code calls the engine.
