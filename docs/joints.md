# Physics joints

A **joint** ties two rigid bodies together, or one body to the world: a door on its hinge, a drawer, a rope, a spring, the
wheels of a car. A joint is an entity with a **Joint** component. Its two fields **A** and **B** say what it joins, and the
joint entity's own place says where. Joints are solved together with the contacts, so a car on its wheels, a swinging door
and a pile of crates all work in the same scene.

## Setting one up in the editor

1. Give the bodies a **Collider** and a **RigidBody** as usual.
2. Create an empty entity where the joint should be (for a door: at the hinge) and add a **Joint**.
3. Pick the **Type**, then fill in **A** and **B** in the inspector. **B** left empty means the world. A **B** without a
   RigidBody (a doorframe, a wall) stays where it is.
4. Turn the joint entity so that its **local Y axis** (the green arrow of the move tool in local mode) points along the hinge
   or the slide direction.

The viewport draws every joint in orange: a cross where it is, the axis, the range a limit allows, the line of a rope or a
spring, and a thin line to each body. Move and turn the joint entity with the usual tools; the inspector, undo and prefabs
work as for any component.

The place is read when the physics first sees the joint (when you press Play, or when the joint is added) and again when **A**
or **B** change. To keep a joint at the right place on a body that is moved while the game runs, make the joint a child of **A**.

## Types

| Type | What it does | Uses |
| --- | --- | --- |
| **Fixed** | Welds A to B. | |
| **Ball** | They share a point and turn any way round it: a lamp on a chain, a shoulder. | |
| **Hinge** | They share a point and turn about the Y axis only: doors, wheels, flaps. | Limit (angles), Motor |
| **Slider** | They move along the Y axis only and cannot turn: drawers, lifts, pistons. | Limit (distances), Motor |
| **Rope** | The two ends stay no further apart than **Distance Max** (and no closer than **Distance Min**). Min = max is a rigid rod. | Distance Min/Max, Anchor B |
| **Spring** | Pulls the two ends toward **Rest Length**, softly. | Rest Length, Frequency, Damping Ratio, Anchor B |

For a rope or a spring, one end is at the joint entity and the other at **Anchor B**: a point in B's own space (in the world
when B is empty). A **Distance Max** of 0 (rope) or **Rest Length** of 0 (spring) means "how far apart they start", so you can
place the two ends and leave the number alone.

## Fields

- **Collide Connected**: off by default, so a door can sit in its frame. Turn it on to let A and B push on each other.
- **Limit**: keep a hinge between **Angle Min** and **Angle Max** (0 is the pose it was placed in, within -180 to 180 degrees),
  or a slider between **Distance Min** and **Distance Max** (metres along the axis from where it was placed).
- **Motor**: drives a hinge or slider toward **Motor Speed** (rad/s or m/s, A relative to B) with at most **Motor Force**
  (N*m or N). A low force is a brake or a gentle push; a high one holds its speed against a load.
- **Frequency** and **Damping Ratio** (spring): the stiffness as swings per second (0.5 soft, 5 stiff), and 0 for a spring that
  bounces on, 1 for one that settles without overshoot.
- **Break Force** / **Break Torque**: the joint breaks when it holds more than this many N, or N*m. 0 never breaks. A broken
  joint holds nothing and stays broken: **Broken** is a field you can set and clear (mending takes the place from the joint
  entity again). **Force** and **Torque** show how hard it held in the last step.

## From a script

Joints are components, so every language that can add a component can make one. In Lua:

```lua
local door  = world:spawn("Door")
world:set_position(door, vector3(0.5, 1, 0))
world:add(door, "Collider",  { shape = "Box", half_extents = vector3(0.5, 1, 0.05) })
world:add(door, "RigidBody", { mass = 20 })

local hinge = world:spawn("Door hinge")
world:set_position(hinge, vector3(0, 1, 0))
world:add(hinge, "Joint", { type = "Hinge", a = door, limit = true, angle_min = -1.6, angle_max = 1.6 })

-- later
local j = world:get(hinge, "Joint")
j.motor = true; j.motor_speed = 2          -- open it
if j.force > 5000 then j.broken = true end  -- or let break_force do that
Physics.wake(door)                           -- after moving things by hand
```

Setting `broken`, `a`, `b` or the limits takes effect on the next step. A body that is asleep wakes when a joint it hangs from
breaks, or when what it is joined to moves.

## How it behaves

- Joints are solved with the contacts in the same iterations (24 a step when the scene has any joint, 10 otherwise), with the
  force of the last step as the first guess. An error is closed by a stiff, damped spring instead of a plain correction speed,
  and a few iterations after the bodies have moved take that speed out again. This is what keeps long chains from pumping
  energy in. A hanging chain therefore stretches a little under load.
- Joined bodies sleep and wake together.
- A weight on a chain of light links stretches it: with the weight 20 times as heavy as the links, a 4 m chain stretches by under 1%;
  at 100 times by about 3%, at 300 times by about 9%, and at 1000 times it holds but is a third longer. Hold a heavy body with
  several joints, or make the links heavier.
- Results are the same on every run and with any number of threads.
- A body parented to another entity is moved in world space (as for any RigidBody): keep joined bodies as scene roots.
- Hinge limits work within -180 to 180 degrees; a wheel that spins freely needs no limit.

## Not included

Ragdolls (cone and twist limits), a six-axis free joint, cloth and soft bodies, and joints in 2D physics. A ragdoll can be
built from Ball and Hinge joints with limits.
