// Nuklear and sokol_nuklear (vendored in third_party/) are compiled here, once, for the
// whole editor. The file builds without warning flags: the code is not ours to change.
#define NK_IMPLEMENTATION
#include "nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#define SOKOL_NUKLEAR_IMPL
#include "sokol_nuklear.h"
