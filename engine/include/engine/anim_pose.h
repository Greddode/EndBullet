#ifndef EB_ANIM_POSE_H
#define EB_ANIM_POSE_H

#include <stdbool.h>
#include "raylib.h"

// Sampling skeletal clips by hand, without skinning anything: where a bone is, for sockets
// and for crossfades. A pose is in the model's own space (clips store each bone's final
// transform, not one relative to its parent), the same space the skinned mesh is in.

#define ANIM_FRAMES_PER_SECOND 60.0f      // raylib 6 (and fbx_model.c) sample clips at 60 a second

// The clip's frame (fractional) at time seconds: wrapped when loop, else held at the last.
float     Anim_Frame(const ModelAnimation *clip, float time, bool loop);
// Bone number of name in the model's skeleton, -1 if it has no such bone.
int       Anim_FindBone(const Model *model, const char *name);
// Bone's transform at a (fractional) frame of a clip, interpolating between its keyframes.
Transform Anim_SampleBone(const ModelAnimation *clip, float frame, int bone);
// Lerp for the position and scale, slerp for the rotation. t 0 = a, 1 = b.
Transform Anim_BlendTransform(Transform a, Transform b, float t);
// The transform as a matrix (scale, then rotation, then translation).
Matrix    Anim_TransformMatrix(Transform t);
// 0..1 -> 0..1, easing in and out: how a crossfade's progress becomes its weight.
float     Anim_Ease(float t);

#endif
