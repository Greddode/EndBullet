# Mist (volumetric fog)

Air that light shows in: shafts of sun between trees and through windows, the cone of a spot light, a glow round street lamps, and shadows that fall through it. It has the lamps' colours and moves with them.

Switch on **Mist** in a `PostFx` (right-click > "Create post-processing").

| Field | What it does |
|---|---|
| Mist color | The colour of the air |
| Mist density | 0.02 is a light mist, 0.2 leaves a few metres of sight. 0: only in MistVolumes |
| Mist light | How strongly the sun, the sky and lamps light it |
| Mist glow | 0 is lit the same from every side; higher is brighter when you look towards a light |
| Mist ground, Mist height | It lies on that height and thins out over so many metres above it. Height 0: the same everywhere |
| Mist distance | How far from the camera it is drawn, metres. Shorter is finer. With density 0, MistVolumes are drawn at any distance |
| Mist patches, Mist drift | How uneven it is, and how fast the patches move (metres a second) |

## Mist in one place

A `MistVolume` (right-click > "Create mist volume here") is a box with more of it: a swamp, a smoky room, steam over a street. It has its own density and colour, and begins softly inside its sides (**Blend**). With a density **below 0** it takes mist away: a house that is clear inside while the street is not. The eight nearest to the camera are used.

A MistVolume needs a `PostFx` with Mist on. The menu sees to that: it switches it on with a density of 0, so that only the box has any.

## Good to know

- **Shadows make the shafts.** The sun needs Realtime or Baked shadows, a lamp needs **Cast Shadows**. The sun's shadows reach half of the Light's **Shadow distance** from the camera, so keep Mist distance at or below that; further off the mist is lit everywhere.
- Use **Fog** in the same `PostFx` for the far distance. The two work together.
- It is laid over the finished 3D picture by the distance of the solid things. Glass, particles and sprites get as much mist as what lies behind them.
- Voxel worlds and terrain are covered like everything else. First-person arms stay clear.
- Many lamps that reach the same air cost the most. The quality setting `mist` switches it off on slow computers; Low does so at first.
- Screen reflections show the scene without its mist.
