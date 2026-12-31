# Light from the sky, and reflection probes

## The sky lights the scene

A `Sky` with **Light** above 0 lights everything outdoors, in place of the Directional light's flat ambient colour. Each surface gets the light of the part of the sky it faces: tops the sky's colour, undersides the ground's. Shiny surfaces and metals reflect it, sharp when smooth and blurred when rough. It works on models, Scatter copies, animated models, terrain and water, and in material shaders that use `//@lighting`. Voxel worlds keep their own light.

| Field | What it does |
|---|---|
| Mode | Color, Picture (a panorama), Gradient, or Realistic |
| Color | The sky; the horizon of a gradient. Also the fog's colour |
| Top, Ground | A gradient's colour straight up, and below the horizon. Ground also lights things from below when the mode is Color |
| Sun size, Sun glow | A gradient shows the sun where the Directional light comes from |
| Light | How much the sky lights the scene. 0, the default: not at all, so older scenes look as they did |
| Reflections | How strong its reflections are |

A sky made with Create > sky is Realistic with some clouds and Light at 0.6; the project templates start with a gradient. With Light near 1 and a sun, bright colours can go past white: add a `PostFx` with a tone curve, or lower one of them.

The sky's maps are made again only when the sky changes (or, with a gradient, the sun).

## A realistic sky with clouds

In the mode **Realistic** the colours come from where the Directional light shines from: blue by day, red at dusk, stars at night. **Haze** makes the air paler, and **Color sun** gives the light itself the colour of the hour.

**Clouds** is how much of the sky heaped clouds cover (1: overcast), and **High clouds** adds thin streaks. They move the way the Wind blows, and **Cloud shadows** is how dark their shadows on the ground are. The camera cannot fly through them.

## Reflection probes

The sky also shines into rooms and caves. A `ReflectionProbe` there takes a picture of its surroundings, and what is inside its box is lit by that picture and reflects it instead of the sky. Right-click > "Create reflection probe here", then set **Size** so the box just holds the room.

- **Once** takes the picture when the scene starts and when the probe is moved. After something in the room changes, call `ReflectionProbe.Capture(entity)` from a script (no entity: every probe), or press Capture in the Inspector. Animated models are left out. A level that loads in pieces around the camera needs a Capture when they have arrived.
- **Realtime** takes it all the time, one side of the surroundings a frame, so moving things show. It draws the scene once more a frame.
- **Box projection** lines reflections up with the box's walls, for rooms. Turn it off in open places.
- **Blend** is how many metres inside the walls the probe takes to fade in. Where boxes overlap, the smaller wins.

The 11 probes nearest to the camera are used. A picture holds the sky's light but not that of other probes, and particles are not in it.

## Checking it

`bench_environment` (needs a display; under Xvfb it runs on software OpenGL, and the Direct3D 11 build runs under Wine) draws small scenes and checks their pixels: even light, a gradient, a room with six coloured walls in a mirror ball, and shadows.
