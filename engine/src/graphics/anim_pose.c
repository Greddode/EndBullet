#include "engine/anim_pose.h"
#include "raymath.h"
#include <math.h>
#include <string.h>

float Anim_Frame(const ModelAnimation *clip, float time, bool loop) {
    if (!clip || clip->keyframeCount <= 1) return 0;
    float last = (float)(clip->keyframeCount - 1), at = time * ANIM_FRAMES_PER_SECOND;
    if (loop) {
        at = fmodf(at, last);
        if (at < 0) at += last;
        return at;
    }
    return Clamp(at, 0, last);
}

int Anim_FindBone(const Model *model, const char *name) {
    if (!model || !name || !model->skeleton.bones) return -1;
    for (unsigned i = 0; i < model->skeleton.boneCount; i++)
        if (strncmp(model->skeleton.bones[i].name, name, sizeof model->skeleton.bones[i].name) == 0) return (int)i;
    return -1;
}

Transform Anim_SampleBone(const ModelAnimation *clip, float frame, int bone) {
    Transform id = { { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 } };
    if (!clip || !clip->keyframePoses || clip->keyframeCount <= 0 || bone < 0) return id;
    int a = (int)frame, b = a + 1;
    float k = Clamp(frame - (float)a, 0, 1);
    if (a >= clip->keyframeCount) a %= clip->keyframeCount;
    if (b >= clip->keyframeCount) b = clip->keyframeCount - 1 > a ? a + 1 : a;
    return Anim_BlendTransform(clip->keyframePoses[a][bone], clip->keyframePoses[b][bone], k);
}

Transform Anim_BlendTransform(Transform a, Transform b, float t) {
    return (Transform){ Vector3Lerp(a.translation, b.translation, t),
                        QuaternionSlerp(a.rotation, b.rotation, t),
                        Vector3Lerp(a.scale, b.scale, t) };
}

Matrix Anim_TransformMatrix(Transform t) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(t.scale.x, t.scale.y, t.scale.z), QuaternionToMatrix(t.rotation)),
                          MatrixTranslate(t.translation.x, t.translation.y, t.translation.z));
}

float Anim_Ease(float t) {
    t = Clamp(t, 0, 1);
    return t * t * (3 - 2 * t);
}
