#ifndef ENGINE_MATERIAL_KIT_H
#define ENGINE_MATERIAL_KIT_H
// Materials for a whole folder of an asset pack, from the names of its pictures. "T_Wall_BC.png", "T_Wall_N.png" and
// "T_Wall_ORM.png" become "Wall.mat" next to them, with each picture in its place; the slots of the folder's models that have no
// material yet get the one whose name fits theirs ("M_Wall"). See docs/asset-packs.md for the names it knows.
// The normal maps' direction (green up or down) is worked out from the pictures themselves. A material that exists already is kept
// as it is. Works on files only: no window is needed.
#include "engine/reflect.h"
#include <stdbool.h>

typedef enum {
    KIT_NONE, KIT_ALBEDO, KIT_NORMAL, KIT_ROUGHNESS, KIT_GLOSS, KIT_METALLIC, KIT_OCCLUSION, KIT_ORM, KIT_RMO, KIT_MRO,
    KIT_UNITY_MASK, KIT_UNITY_METALLIC, KIT_HEIGHT, KIT_EMISSION, KIT_OPACITY, KIT_MAPS
} KitMap;

typedef struct {
    int pictures;                      // looked at
    int unknown;                       // whose name says nothing
    int made, kept;                    // materials: new, and there already
    int models, slots;                 // models with slots that got a material, and how many slots
    int empty_slots;                   // slots that still have none
} MaterialKitReport;

// What a picture's name says it is, and the name of its surface ("T_Wall_Brick_2K_BaseColor.png": KIT_ALBEDO, "Wall_Brick").
// *green: 1 when the name says green is up (OpenGL), -1 down (DirectX), 0 when it does not say
KitMap MaterialKit_ReadName(const char *file, char *base, int size, int *green);
// folder: under the project folder root ("assets/castle"), with the folders in it. False when nothing could be read
bool   MaterialKit_Make(const char *root, const char *folder, MaterialKitReport *report);
// The names of a model file's material slots (0 is the one parts without a material use, ""). Returns how many slots
int    MaterialKit_SlotNames(const char *full_path, char (*out)[64], int max);
#endif
