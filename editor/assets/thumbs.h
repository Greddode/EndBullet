#ifndef THUMBS_H
#define THUMBS_H
// Thumbnails of textures, models and prefabs (their first model) for the Files panel.
// Asked for while drawing the UI; made in the draw callback, one per frame, and kept in
// memory (the least recently shown ones go first). A file that changes is made again.
#include <stdbool.h>
#include "ui/nk_config.h"

#define THUMB_SIZE 96

bool Thumbs_Has(const char *rel);                       // a kind that gets one
bool Thumbs_Get(const char *rel, struct nk_image *out); // false while it is being made, or none
void Thumbs_Render(void);                               // before the UI: makes one that was asked for
void Thumbs_Clear(void);                                // another project, or the editor closes
#endif
