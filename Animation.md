# Animation, sockets and first-person arms

A model with an **Animator** plays one of its clips (`clip`, `speed`, `loop`). This page covers changing clips smoothly,
holding things in a hand, and drawing arms and a weapon in first person.

## Crossfades

```lua
Animator.Play(hero, "walk", 0.25)   -- blend from what it plays now into "walk" over a quarter second
Animator.Play(hero, "idle", 0)      -- a cut
if Animator.Fading(hero) then ... end
print(Animator.Clip(hero))
```

- Playing the clip that is already current changes nothing, so you can call it every frame.
- Both clips keep moving while they blend. The blend is per bone and eased in and out.
- Changing `clip` on the component directly is still a hard cut. Starting a new fade while one is running drops the
  clip that was fading out.
- In C: `Animator_Play`, `Animator_Clip`, `Animator_Fading` (`scene.h`).

See [[Animation Graphs|Animation-Graphs]] for choosing clips with a state machine instead of calling `Animator.Play` from scripts.

## Sockets

Add a **Socket** component to a child of the animated model and type the bone's name:

```
Hero            (Model + Animator)
  Sword         (Model, Socket bone = "Hand.R")   <- follows the bone, through every clip and crossfade
    Glow        (anything under it comes along)
```

The sword's Transform is relative to the bone, so use it to set the grip. A name that is not in the skeleton leaves the
child at the model's origin. Bone positions come from the clip itself (no skinning), so sockets are cheap.

## First-person arms and weapons

Give the arms entity a **ViewModel** component (`fov` is its own vertical field of view, 60 by default) and parent it to
the camera. It, and everything under it, is left out of the normal pass and drawn last with the depth
cleared, so it never pokes into a wall. `shadows` (on by default) makes it cast a shadow into the world from where
it actually is; turn it off for arms that should not. A held weapon goes under the arms with a Socket on the hand bone.

Games call `Scene_DrawViewModels(world, models)` at the end of the 3D pass (the built-in game does).
In the editor's 3D view the view model shows where it sits in the scene, over everything.

## Limits

- Sockets follow bones exactly, but the model's own import transform is not applied to them.
- Only Animators on the parent are used: an Animator on the socket entity itself does nothing for the socket.
- D3D11 was not tested.
