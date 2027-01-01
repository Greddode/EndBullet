#ifndef ENGINE_CARDS_H
#define ENGINE_CARDS_H
// Cards: flat pictures of a model for copies far away (Scatter's card_distance). A model is drawn once from 16 sides and three
// heights, its colour and its normals, into two pictures; a copy is then two triangles that turn to the camera, show the nearest of
// those views and are lit like the model. Private to the engine.
#include "engine/render.h"
#include <raylib.h>
#include <stdbool.h>

typedef struct {
    const Mesh *mesh;
    float color[4], tiling[2], cut, rough;       // cut: the opacity that is cut away
    bool  two_sided;
    unsigned albedo;                             // image id, 0: none
} CardPart;
typedef struct Card Card;

// The model's pictures, made now if there are none or the stamp is another one. NULL when that fails. The pointer lasts until the next call
Card *Cards_Of(const char *model, const char *material, int stamp, const CardPart *parts, int count, Matrix node, BoundingBox bounds);
// The same with a view of 'view' pixels (16 to 160): small things far away need fewer, and a town has hundreds of models
Card *Cards_OfSized(const char *model, const char *material, int stamp, const CardPart *parts, int count, Matrix node, BoundingBox bounds, int view);
bool  Cards_Current(const char *model, const char *material, int stamp);      // made, and from this stamp
bool  Cards_Has(const char *model, const char *material);
void  Cards_Add(const Card *card, Vector3 at, float yaw, float size);       // a copy for the next Cards_Draw
// Draws the copies added since the last one, in colours between the two tints. leafy: light that shines through. Returns the draw calls
int   Cards_Draw(const Card *card, Vector3 eye, const float tints[8], float leafy);
void  Cards_Clear(void);
const char *cards_bake_vs_source(void), *cards_bake_fs_source(void);
const char *cards_vs_source(void);                // for tests that compile them without a GPU
char       *cards_fs_source(void);                // free it
#endif
