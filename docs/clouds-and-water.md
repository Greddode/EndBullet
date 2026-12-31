# A realistic sky, clouds, and water

## The sky

Set a `Sky`'s **Mode** to Realistic, or use Create > sky. Its colours come from where the Directional light shines from: blue by day, orange and red when the sun is low, dark with stars when it is below the horizon. Turn the light and the time of day changes, with the fog and the light the sky gives.

| Field | What it does |
|---|---|
| Haze | Dust and damp in the air: 0 is a mountain top, 1 a normal day, higher is paler |
| Color sun | The Directional light takes the colour the air gives it: white at noon, orange when low. Its own colour is multiplied with that |
| Stars | How bright they are at night |
| Clouds | How much of the sky heaped clouds cover. 0: none, 1: overcast |
| High clouds | Thin streaks far up |
| Cloud color, height, depth, size, speed | Height and depth are metres. The clouds move the way the `Wind` blows |
| Cloud shadows | How dark their shadows on the ground are. They move with the clouds |

The clouds are drawn a piece at a time over many frames, so they cost little. They are a picture of the sky: the camera cannot fly through them.

## Water

Create > water makes a clear sheet. `Water` components from before have **Clarity** 0 and stay the plain sheet they were; raise it to get the rest.

| Field | What it does |
|---|---|
| Clarity | How many metres one sees into it: 1 a muddy river, 5 a lake, 25 a clear sea |
| Color | The colour that gets furthest through the water |
| Deep color | What comes back from its depth |
| Ripples | Small waves on the surface |
| Waves, Wave length | Metres from the lowest to the highest, and from one to the next. They run the way the `Wind` blows |
| Flow | Metres a second along x and z, for a river |
| Foam | At the shore, around things that stand in it, and on high waves |
| Caustics | The moving lines of sunlight on the ground below |

With the camera under the surface, the water becomes the fog.

`Water.WaveAt(x, z)` is the height of the surface with its waves at this moment, for boats and things that float. `Water.LevelAt`, `Water.Depth` and `Water.Contains` leave the waves out.

- What is under the water comes from the picture of the solid things, as with glass: other see-through things and particles do not show through it. Reflection probes show water without its bottom.
- For reflections of what stands around it, switch on **Screen reflections** in a `PostFx`.
- One sheet is flat and level. A river that runs downhill needs several.
