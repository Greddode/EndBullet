// Pictures made ready for surfaces (texture_cook.h) and their block compression (blocks.h)
#include "test.h"
#include "assets/blocks.h"
#include "assets/texture_cook.h"
#include "engine/material.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <stdlib.h>
#include <string.h>

#define N 128
#define DIR "texture_cook_tmp"

static unsigned char px[N * N * 4], back[N * N * 4], blocks[N * N * 2];

static void paint(void) {                        // soft hills of colour with fine noise, as photographs have
    srand(7);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            unsigned char *p = px + (y * N + x) * 4;
            float a = sinf((float)x * 0.09f) * 60 + cosf((float)y * 0.07f) * 40;
            int n = rand() % 13 - 6;
            p[0] = (unsigned char)(128 + a + (float)n); p[1] = (unsigned char)(110 + a * 0.8f + (float)n); p[2] = (unsigned char)(90 + a * 0.5f + (float)n); p[3] = 255;
        }
}

static double psnr(int channels) {
    double e = 0;
    for (int i = 0; i < N * N; i++) for (int c = 0; c < channels; c++) { double d = (double)px[i * 4 + c] - back[i * 4 + c]; e += d * d; }
    e /= N * N * channels;
    return e > 0 ? 10 * log10(255.0 * 255.0 / e) : 99;
}

TEST(compression_keeps_the_picture) {
    paint();
    Blocks_Encode(RENDER_FORMAT_BC7, px, N, N, blocks);
    CHECK(Blocks_Decode(RENDER_FORMAT_BC7, blocks, N, N, back));
    double q = psnr(3);
    printf("    BC7 %.1f dB\n", q);
    CHECK(q > 42);
    bool solid = true;
    for (int i = 0; i < N * N; i++) solid = solid && back[i * 4 + 3] == 255;
    CHECK(solid);
    Blocks_Encode(RENDER_FORMAT_BC5, px, N, N, blocks);
    CHECK(Blocks_Decode(RENDER_FORMAT_BC5, blocks, N, N, back));
    printf("    BC5 %.1f dB\n", psnr(2));
    CHECK(psnr(2) > 44);
    CHECK_EQ_INT(Blocks_LevelSize(RENDER_FORMAT_BC7, N, N), N * N);
    CHECK_EQ_INT(Blocks_LevelSize(RENDER_FORMAT_BC4, 1, 1), 8);
    CHECK_EQ_INT(Blocks_ChainSize(RENDER_FORMAT_RGBA8, 4, 2, 3), (8 + 2 + 1) * 4);
}

TEST(flat_and_two_coloured_blocks) {
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < N * N; i++) { bool on = k && (i & 1); unsigned char *p = px + i * 4; p[0] = on ? 250 : 13; p[1] = on ? 3 : 77; p[2] = on ? 128 : 201; p[3] = on ? 0 : 255; }
        Blocks_Encode(RENDER_FORMAT_BC7, px, N, N, blocks);
        CHECK(Blocks_Decode(RENDER_FORMAT_BC7, blocks, N, N, back));
        int worst = 0;
        for (int i = 0; i < N * N * 4; i++) { int d = abs(px[i] - back[i]); if (d > worst) worst = d; }
        CHECK(worst <= 1);
    }
}

static Picture make(int w, int h, int use, TextureSettings s) {     // from the top left of px
    unsigned char *copy = malloc((size_t)w * (size_t)h * 4);
    for (int y = 0; y < h; y++) memcpy(copy + y * w * 4, px + y * N * 4, (size_t)w * 4);
    Picture p;
    CHECK(TextureCook_FromPixels(copy, w, h, use, s, NULL, &p));
    return p;
}

TEST(channels_are_put_where_the_shader_reads_them) {
    for (int i = 0; i < N * N; i++) { px[i * 4] = 10; px[i * 4 + 1] = 60; px[i * 4 + 2] = 110; px[i * 4 + 3] = 200; }
    struct { int use, r, g, b; } want[] = {
        { TEX_DATA, 10, 60, 110 }, { TEX_DATA + PACKED_UNITY_MASK * TEX_LAYOUT, 60, 55, 10 }, { TEX_DATA + PACKED_UNITY_METALLIC * TEX_LAYOUT, 255, 55, 10 },
        { TEX_DATA + PACKED_RMO * TEX_LAYOUT, 110, 10, 60 }, { TEX_DATA + PACKED_MRO * TEX_LAYOUT, 110, 60, 10 }, { TEX_GREY + TEX_INVERT, 245, 195, 145 } };
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        Picture p = make(8, 8, want[i].use, (TextureSettings){ 0, true });
        CHECK_EQ_INT(p.data[0], want[i].r); CHECK_EQ_INT(p.data[1], want[i].g); CHECK_EQ_INT(p.data[2], want[i].b);
        free(p.data);
    }
    for (int i = 0; i < N * N; i++) { px[i * 4] = 128; px[i * 4 + 1] = 200; px[i * 4 + 2] = 230; px[i * 4 + 3] = 255; }
    Picture p = make(16, 16, TEX_NORMAL + TEX_FLIP_GREEN, (TextureSettings){ 0, false });
    CHECK_EQ_INT(p.format, RENDER_FORMAT_BC5);
    unsigned char out[16 * 16 * 4];
    CHECK(Blocks_Decode(p.format, p.data, 16, 16, out));
    CHECK(abs(out[0] - 128) <= 1 && abs(out[1] - 55) <= 1);
    free(p.data);
}

TEST(sizes) {
    paint();
    Picture p = make(128, 64, TEX_COLOR, (TextureSettings){ 32, false });         // capped
    CHECK_EQ_INT(p.width, 32); CHECK_EQ_INT(p.height, 16); CHECK_EQ_INT(p.levels, 6); CHECK_EQ_INT(p.format, RENDER_FORMAT_BC7);
    free(p.data);
    p = make(101, 50, TEX_GREY, (TextureSettings){ 0, false });                   // to whole blocks
    CHECK_EQ_INT(p.width, 100); CHECK_EQ_INT(p.height, 52); CHECK_EQ_INT(p.format, RENDER_FORMAT_BC4);
    free(p.data);
}

TEST(thin_leaves_stay_in_the_distance) {
    for (int i = 0; i < N * N; i++) { bool leaf = i % N % 8 < 3; px[i * 4] = 20; px[i * 4 + 1] = leaf ? 200 : 0; px[i * 4 + 2] = 20; px[i * 4 + 3] = leaf ? 255 : 0; }
    Picture p = make(N, N, TEX_COLOR, (TextureSettings){ 0, true });
    const unsigned char *at = p.data;
    for (int level = 0, n = N; level < 5; level++, at += n * n * 4, n /= 2) {
        int on = 0, green = 0;
        for (int i = 0; i < n * n; i++) if (at[i * 4 + 3] >= 128) { on++; green += at[i * 4 + 1]; }
        CHECK((float)on / (float)(n * n) > 0.3f);
        CHECK(on && green / on > 150);                                           // no dark rims from the pixels that are not there
    }
    free(p.data);
}

TEST(files) {
    paint();
    SaveFile_MakeFolder(DIR);
    Picture p = make(N, N, TEX_COLOR, (TextureSettings){ 0, false }), q;
    CHECK(TextureCook_Write(DIR "/a.dds", 77, &p));
    CHECK(TextureCook_Fresh(DIR "/a.dds", 77));
    CHECK(!TextureCook_Fresh(DIR "/a.dds", 78));
    CHECK(!TextureCook_Read(DIR "/a.dds", 78, 0, &q));
    CHECK(TextureCook_Read(DIR "/a.dds", 77, 0, &q));
    CHECK(q.size == p.size && memcmp(q.data, p.data, p.size) == 0);
    free(q.data);
    CHECK(TextureCook_Read(DIR "/a.dds", 0, 40, &q));                            // only the small ones
    CHECK_EQ_INT(q.width, 32); CHECK_EQ_INT(q.levels, 6);
    CHECK(memcmp(q.data, p.data + p.size - q.size, q.size) == 0);
    free(q.data);
    PictureInfo info, whole;                                                     // what streaming needs: the file's size, and what a level costs
    CHECK(TextureCook_Info(DIR "/a.dds", 77, &info) && !TextureCook_Info(DIR "/a.dds", 78, &info));
    CHECK(TextureCook_Info(DIR "/a.dds", 0, &info) && info.width == N && info.height == N && info.levels == p.levels && info.format == p.format);
    int sw, sh;
    CHECK(TextureCook_BytesAt(&info, 0, &sw, &sh) >= p.size && sw == N);      // (more when the card cannot take the blocks)
    CHECK(TextureCook_BytesAt(&info, 40, &sw, &sh) > 0 && sw == 32 && sh == 32);
    CHECK(TextureCook_BytesAt(&info, 40, NULL, NULL) < TextureCook_BytesAt(&info, 0, NULL, NULL) / 8);
    CHECK(TextureCook_ReadWhole(DIR "/a.dds", 0, 40, &q, &whole) && whole.width == N && q.width == 32);
    free(q.data);
    int n = 0;
    unsigned char *file = LoadFileData(DIR "/a.dds", &n);                        // as a picture in a project: taken as it is
    CHECK(TextureCook_Make(file, (size_t)n, TEX_COLOR, (TextureSettings){ 0, false }, NULL, &q));
    CHECK(q.size == p.size && q.format == RENDER_FORMAT_BC7);
    free(q.data);
    CHECK(!TextureCook_Make(file, 200, TEX_COLOR, (TextureSettings){ 0, false }, NULL, &q));       // cut short
    file[28] = 200;                                                             // more levels than there can be
    CHECK(!TextureCook_Make(file, (size_t)n, TEX_COLOR, (TextureSettings){ 0, false }, NULL, &q));
    UnloadFileData(file);
    free(p.data);
    // A DXT1 file as other tools write it: a red block, and one with a hole
    unsigned char dxt[128 + 16] = { 'D', 'D', 'S', ' ', 124 };
    dxt[12] = 4; dxt[16] = 8; dxt[80] = 4; memcpy(dxt + 84, "DXT1", 4);
    dxt[129] = 0xf8;                                                            // colour 0 red
    dxt[138] = 0xff; dxt[139] = 0xff; memset(dxt + 140, 0xff, 4);               // colour 0 < colour 1, and all pixels number 3
    CHECK(TextureCook_Make(dxt, sizeof dxt, TEX_COLOR, (TextureSettings){ 0, true }, NULL, &q));
    CHECK(q.width == 8 && q.data[0] == 255 && q.data[1] == 0 && q.data[3] == 255 && q.data[4 * 4 + 3] == 0);
    free(q.data);
    atomic_bool stop = true;
    unsigned char *copy = calloc(64 * 64, 4);
    CHECK(!TextureCook_FromPixels(copy, 64, 64, TEX_COLOR, (TextureSettings){ 0, false }, &stop, &q));
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    TextureCook_Init();
    RUN(compression_keeps_the_picture);
    RUN(flat_and_two_coloured_blocks);
    RUN(channels_are_put_where_the_shader_reads_them);
    RUN(sizes);
    RUN(thin_leaves_stay_in_the_distance);
    RUN(files);
    return TEST_RESULT();
}
