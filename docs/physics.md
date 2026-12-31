# Rigid bodies: how they behave

A `Collider` gives an entity a shape, a `RigidBody` makes it fall and get pushed. Everything here works by itself; there is nothing to switch on. Joints are in [joints.md](joints.md).

## What to expect

- **Stacks and piles stand still.** A contact keeps its force from one step to the next, and each step of 1/60 s is solved in four smaller ones. Boxes meet face to face, so a box also rests on a post narrower than itself.
- **Touching bodies sleep as a group.** When all bodies that touch each other (or are joined) have been still for half a second, they fall asleep together and cost next to nothing. All of them wake when one is hit, when a still collider beside them moves or is removed, or when the game moves one of them.
- **Ground that changes wakes who rests on it.** Dig or raise terrain, cut a hole, change voxels, undo an edit or swap the terrain: bodies whose own piece of ground changed wake, the others sleep on. It makes no difference whether the editor, a script or a loaded game did it. Where streamed ground is unloaded, sleeping bodies stay asleep in place. When it is back they go on sleeping, or wake if it was changed in the meantime.
- **Fast bodies do not pass through walls.** A body that moves far for its size in one step is swept along its way and stops at the first thing it meets. The bounce comes in the next step. Turning is not swept: a long bar that only spins fast can still pass through something thin.
- **Seams do not catch.** Things slide over floors made of tiles or triangles without hitting the edges between them.
- **Things the game moves.** A door or lift without a RigidBody pushes bodies ahead of it, but they do not ride along sideways. For a platform that carries them, add a RigidBody with mass 0 and set its velocity as well as its position.

## What does not wake a sleeping body

Writing its velocity. Call `Physics.wake(entity)` after that.

## Speed

Still colliders are in a tree of their own, which is only built when many have been added or removed. Bodies and things that moved lately are in a second, small one. So a large level costs little while it stands still. A still collider that starts to move changes to the small tree, and goes back when it has been still for a second and others wait with it.

Measured with `bench_physics` (Release build, 4-core cloud machine):

| Scene | Time for one step |
|---|---|
| 500 boxes in a pile, asleep after 1.8 s | 0.15 ms on average over the first seconds |
| 2,000 mixed shapes in a pile, awake | 4.9 ms |
| 100,000 still colliders, 200 bodies | 2.6 ms, also while a door moves or a body is added every step |

## Limits

- A stack of 20 equal boxes stands. One of 40 sways and falls over.
- Overlaps are pushed apart softly: a box sinks in a few centimetres under something 100 times heavier.
- Only spheres, capsules and boxes can be moving bodies. A mesh collider is scenery; a falling body with one uses its box.
