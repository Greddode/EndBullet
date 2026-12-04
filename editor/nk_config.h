#ifndef NK_CONFIG_H
#define NK_CONFIG_H
// Nuklear's options, the same for every file that includes nuklear.h (they change its structs).
#define NK_INCLUDE_FIXED_TYPES
#define NK_INCLUDE_STANDARD_BOOL
#define NK_INCLUDE_STANDARD_IO
#define NK_INCLUDE_STANDARD_VARARGS
#define NK_INCLUDE_DEFAULT_ALLOCATOR
#define NK_INCLUDE_VERTEX_BUFFER_OUTPUT
#define NK_INCLUDE_FONT_BAKING
#define NK_INCLUDE_DEFAULT_FONT          // sokol_nuklear bakes it (ProggyClean, MIT); the editor uses Inter
#include "nuklear.h"
#endif
