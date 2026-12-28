// Vertex and index buffers (render.h): immutable sokol buffers, ids in a table. A buffer
// changed with Render_UpdateBuffer (CPU skinning, terrain edits) keeps a CPU copy that is
// streamed into a transient buffer each time it is drawn. Attributes a mesh lacks come from
// one-value buffers stepped per instance, as glVertexAttrib defaults do.
#include "render_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct { sg_buffer buf; int cap; } Stream;

static struct { RBuf *b; int count, cap; } B;
static Stream streams[256];
static int nstreams, streams_used;
static sg_buffer defaults[RENDER_ATTR_COUNT];

sg_buffer r_default_attr(int a) { return a >= 0 && a < RENDER_ATTR_COUNT ? defaults[a] : (sg_buffer){ 0 }; }

RBuf *r_buffer(uint32_t id) { return (id && (int)id <= B.count && B.b[id - 1].used) ? &B.b[id - 1] : NULL; }

RenderBuffer Render_MakeBuffer(const void *data, int size, bool index) {
    if (!data || size <= 0) return (RenderBuffer){ 0 };
    int slot = -1;
    for (int i = 0; i < B.count; i++) if (!B.b[i].used) { slot = i; break; }
    if (slot < 0) {
        if (B.count == B.cap) {
            int cap = B.cap ? B.cap * 2 : 256;
            RBuf *b = realloc(B.b, (size_t)cap * sizeof *b);
            if (!b) return (RenderBuffer){ 0 };
            B.b = b;
            B.cap = cap;
        }
        slot = B.count++;
    }
    RBuf *b = &B.b[slot];
    memset(b, 0, sizeof *b);
    b->used = true;
    b->size = size;
    b->buf = sg_make_buffer(&(sg_buffer_desc){ .usage = { .vertex_buffer = !index, .index_buffer = index },
                                               .data = { data, (size_t)size } });
    return (RenderBuffer){ (uint32_t)slot + 1 };
}

void Render_FreeBuffer(RenderBuffer id) {
    RBuf *b = r_buffer(id.id);
    if (!b) return;
    sg_destroy_buffer(b->buf);
    free(b->shadow);
    memset(b, 0, sizeof *b);
}

void Render_UpdateBuffer(RenderBuffer id, const void *data, int size, int offset) {
    RBuf *b = r_buffer(id.id);
    if (!b || !data || offset < 0 || size <= 0 || offset + size > b->size) return;
    if (!b->shadow && !(b->shadow = calloc(1, (size_t)b->size))) return;
    memcpy(b->shadow + offset, data, (size_t)size);
}

sg_buffer r_bindable(RBuf *b) {
    if (!b->shadow) return b->buf;
    int pick = -1;
    for (int i = streams_used; i < nstreams; i++) if (streams[i].cap >= b->size) { pick = i; break; }
    if (pick < 0) {
        if (nstreams == (int)(sizeof streams / sizeof streams[0])) return b->buf;    // out of streams: last upload
        pick = nstreams++;
        int cap = 1 << 16;
        while (cap < b->size) cap *= 2;
        streams[pick].buf = sg_make_buffer(&(sg_buffer_desc){ .usage = { .vertex_buffer = true, .write_transient = true },
                                                               .size = (size_t)cap });
        streams[pick].cap = cap;
    }
    if (pick != streams_used) {                   // keep the used ones at the front
        Stream t = streams[pick];
        streams[pick] = streams[streams_used];
        streams[streams_used] = t;
    }
    sg_buffer s = streams[streams_used++].buf;
    sg_write_buffer_transient(&(sg_write_buffer_desc){ .src.data = { b->shadow, (size_t)b->size }, .dst.buffer = s });
    return s;
}

void r_buffers_frame_end(void) { streams_used = 0; }

void r_buffers_init(void) {
    static const float zero4[4] = { 0, 0, 0, 0 }, normal[3] = { 0, 0, 1 }, tangent[4] = { 1, 0, 0, 1 };
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    const void *data[RENDER_ATTR_COUNT] = { zero4, zero4, normal, white, tangent, zero4, zero4, zero4 };
    const size_t size[RENDER_ATTR_COUNT] = { 12, 8, 12, 4, 16, 8, 16, 16 };
    for (int a = 0; a < RENDER_ATTR_COUNT; a++)
        defaults[a] = sg_make_buffer(&(sg_buffer_desc){ .usage.vertex_buffer = true, .data = { data[a], size[a] } });
}

void r_buffers_shutdown(void) {
    for (int i = 0; i < B.count; i++) free(B.b[i].shadow);
    free(B.b);
    memset(&B, 0, sizeof B);
    nstreams = streams_used = 0;                 // sg_shutdown frees the GPU objects
}
