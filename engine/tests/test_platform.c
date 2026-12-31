// eb_platform's CPU-side raylib functions: collision tests, text helpers, random numbers, cameras,
// wave conversion and audio stream queueing (no audio device needed).
#include "test.h"
#include <raylib.h>
#include <raymath.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Project_Create asks for "folder/"; Windows' own stat does not find a folder named so
TEST(folders) {
    CHECK_EQ_INT(MakeDirectory("eb_platform_folders/a/"), 0);
    CHECK(DirectoryExists("eb_platform_folders/a"));
    CHECK(DirectoryExists("eb_platform_folders/a/"));
    CHECK(DirectoryExists("eb_platform_folders/"));
}

TEST(collision_2d) {
    CHECK(CheckCollisionRecs((Rectangle){ 0, 0, 10, 10 }, (Rectangle){ 5, 5, 10, 10 }));
    CHECK(!CheckCollisionRecs((Rectangle){ 0, 0, 10, 10 }, (Rectangle){ 11, 0, 5, 5 }));
    Rectangle r = GetCollisionRec((Rectangle){ 0, 0, 10, 10 }, (Rectangle){ 5, 5, 10, 10 });
    CHECK_NEAR(r.x, 5, 1e-6); CHECK_NEAR(r.width, 5, 1e-6);
    CHECK(CheckCollisionCircles((Vector2){ 0, 0 }, 2, (Vector2){ 3, 0 }, 1.5f));
    CHECK(CheckCollisionPointTriangle((Vector2){ 1, 1 }, (Vector2){ 0, 0 }, (Vector2){ 4, 0 }, (Vector2){ 0, 4 }));
    Vector2 hit;
    CHECK(CheckCollisionLines((Vector2){ 0, 0 }, (Vector2){ 2, 2 }, (Vector2){ 0, 2 }, (Vector2){ 2, 0 }, &hit));
    CHECK_NEAR(hit.x, 1, 1e-5);
}

TEST(collision_3d) {
    CHECK(CheckCollisionSpheres((Vector3){ 0 }, 1, (Vector3){ 1.5f, 0, 0 }, 1));
    BoundingBox a = { { 0, 0, 0 }, { 1, 1, 1 } }, b = { { 2, 2, 2 }, { 3, 3, 3 } };
    CHECK(!CheckCollisionBoxes(a, b));
    CHECK(CheckCollisionBoxSphere(a, (Vector3){ 1.5f, 0.5f, 0.5f }, 0.6f));
    RayCollision c = GetRayCollisionSphere((Ray){ { 0, 0, -5 }, { 0, 0, 1 } }, (Vector3){ 0 }, 1);
    CHECK(c.hit);
    CHECK_NEAR(c.distance, 4, 1e-4);
}

TEST(text) {
    CHECK(strcmp(TextSubtext("Hello world", 6, 5), "world") == 0);
    CHECK_EQ_INT(TextFindIndex("abcabc", "ca"), 2);
    char *s = TextReplaceAlloc("a-b-c", "-", "+");
    CHECK(s && strcmp(s, "a+b+c") == 0);
    MemFree(s);
    int n = 0;
    char **parts = TextSplit("x,y,z", ',', &n);
    CHECK_EQ_INT(n, 3);
    CHECK(strcmp(parts[2], "z") == 0);
    CHECK(strcmp(TextToUpper("abC"), "ABC") == 0);
    CHECK(strcmp(TextToSnake("HelloWorld"), "hello_world") == 0);
    CHECK_EQ_INT(GetCodepointCount("h\xc3\xa9"), 2);
}

TEST(random_numbers) {
    SetRandomSeed(7);
    for (int i = 0; i < 100; i++) { int v = GetRandomValue(-3, 3); CHECK(v >= -3 && v <= 3); }
    int high = 0, low = 0;                       // more than rand() gives at once on Windows
    for (int i = 0; i < 200; i++) {
        int v = GetRandomValue(1, 1000000);
        CHECK(v >= 1 && v <= 1000000);
        high += v > 500000;
        v = GetRandomValue(-2147483647 - 1, 2147483647);
        low += v < 0;
    }
    CHECK(high > 50 && high < 150 && low > 50 && low < 150);
    int *seq = LoadRandomSequence(10, 0, 9);
    int seen = 0;
    for (int i = 0; i < 10; i++) seen |= 1 << seq[i];
    CHECK_EQ_INT(seen, 0x3ff);                   // a sequence has no repeats
    UnloadRandomSequence(seq);
}

TEST(camera) {
    Camera cam = { { 0, 0, 10 }, { 0, 0, 0 }, { 0, 1, 0 }, 45, CAMERA_PERSPECTIVE };
    Vector2 p = GetWorldToScreenEx((Vector3){ 0 }, cam, 200, 100);
    CHECK_NEAR(p.x, 100, 1e-3); CHECK_NEAR(p.y, 50, 1e-3);
    UpdateCameraPro(&cam, (Vector3){ 1, 0, 0 }, (Vector3){ 0 }, 0);   // one unit forward
    CHECK_NEAR(cam.position.z, 9, 1e-4);
    Camera2D c2 = { { 10, 10 }, { 0, 0 }, 0, 2 };
    Vector2 w = GetScreenToWorld2D(GetWorldToScreen2D((Vector2){ 3, 4 }, c2), c2);
    CHECK_NEAR(w.x, 3, 1e-4); CHECK_NEAR(w.y, 4, 1e-4);
}

TEST(audio) {
    short pcm[100];
    for (int i = 0; i < 100; i++) pcm[i] = (short)(i * 100);
    Wave w = { 100, 22050, 16, 1, NULL };
    w.data = MemAlloc(sizeof pcm);
    memcpy(w.data, pcm, sizeof pcm);
    WaveFormat(&w, 44100, 32, 2);
    CHECK_EQ_INT(w.frameCount, 200);
    CHECK_EQ_INT(w.channels, 2);
    float *f = w.data;
    CHECK_NEAR(f[20], 500 / 32768.0, 1e-4);       // frame 10 is the source's frame 5, both channels
    CHECK_NEAR(f[21], f[20], 1e-6);
    float *s = LoadWaveSamples(w);
    CHECK_NEAR(s[20], f[20], 1e-6);
    UnloadWaveSamples(s);
    UnloadWave(w);

    SetAudioStreamBufferSizeDefault(512);
    AudioStream st = LoadAudioStream(44100, 16, 1);
    CHECK(IsAudioStreamValid(st));
    short buf[512] = { 0 };
    CHECK(IsAudioStreamProcessed(st));
    UpdateAudioStream(st, buf, 512);
    CHECK(IsAudioStreamProcessed(st));           // one buffer queued: the other is free
    UpdateAudioStream(st, buf, 512);
    CHECK(!IsAudioStreamProcessed(st));
    StopAudioStream(st);                         // drops what was queued
    CHECK(IsAudioStreamProcessed(st));
    UnloadAudioStream(st);
}

TEST(automation) {
    AutomationEventList list = LoadAutomationEventList(NULL);
    CHECK(list.capacity > 0);
    list.events[0] = (AutomationEvent){ 3, 2, { 65, 0, 0, 0 } };   // INPUT_KEY_DOWN, key A, frame 3
    list.count = 1;
    CHECK(ExportAutomationEventList(list, "test_eb_platform_events.rae"));
    AutomationEventList back = LoadAutomationEventList("test_eb_platform_events.rae");
    CHECK_EQ_INT(back.count, 1);
    CHECK_EQ_INT(back.events[0].frame, 3);
    CHECK_EQ_INT(back.events[0].params[0], 65);
    UnloadAutomationEventList(back);
    UnloadAutomationEventList(list);
    remove("test_eb_platform_events.rae");
}

TEST(data) {
    int n = 0;
    char *b64 = EncodeDataBase64((const unsigned char *)"hello", 5, &n);
    CHECK(b64 && strcmp(b64, "aGVsbG8=") == 0);
    MemFree(b64);
    CHECK_EQ_INT(ComputeCRC32((unsigned char *)"hello", 5), 0x3610a686);
#ifdef _WIN32
    CHECK(IsPathAbsolute("C:\\tmp") && IsPathAbsolute("C:/tmp") && !IsPathAbsolute("a/b"));
#else
    CHECK(IsPathAbsolute("/tmp") && !IsPathAbsolute("a/b"));
#endif
}

TEST(images) {
    Image img = GenImageColor(8, 4, RED);
    ImageDrawRectangle(&img, 0, 0, 2, 2, BLUE);
    ImageResize(&img, 16, 8);
    CHECK_EQ_INT(img.width, 16);
    ImageRotateCW(&img);
    CHECK_EQ_INT(img.width, 8); CHECK_EQ_INT(img.height, 16);
    ImageCrop(&img, (Rectangle){ 0, 0, 4, 4 });
    CHECK_EQ_INT(img.width, 4);
    ImageFlipHorizontal(&img);
    ImageColorInvert(&img);
    Color c = GetImageColor(img, 3, 0);                 // the red side, far from the blue corner
    CHECK_EQ_INT(c.r, 255 - RED.r); CHECK_EQ_INT(c.g, 255 - RED.g);   // inverted RED
    UnloadImage(img);
    Image noise = GenImagePerlinNoise(16, 16, 0, 0, 1.0f);
    CHECK(noise.data != NULL);
    UnloadImage(noise);
    Color h = ColorFromHSV(120, 1, 1);
    CHECK_EQ_INT(h.g, 255); CHECK_EQ_INT(h.r, 0);
    CHECK(ColorIsEqual(ColorLerp(BLACK, WHITE, 1.0f), WHITE));
}

TEST(materials) {
    SaveFileText("test_eb_platform.mtl", "newmtl red\nKd 1.0 0.0 0.0\nnewmtl blue\nKd 0.0 0.0 1.0\n");
    int n = 0;
    Material *m = LoadMaterials("test_eb_platform.mtl", &n);
    CHECK_EQ_INT(n, 2);
    if (m && n == 2) {
        CHECK_EQ_INT(m[0].maps[MATERIAL_MAP_DIFFUSE].color.r, 255);
        CHECK_EQ_INT(m[1].maps[MATERIAL_MAP_DIFFUSE].color.b, 255);
        for (int i = 0; i < n; i++) RL_FREE(m[i].maps);
    }
    RL_FREE(m);
    remove("test_eb_platform.mtl");
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(folders);
    RUN(collision_2d);
    RUN(collision_3d);
    RUN(text);
    RUN(random_numbers);
    RUN(camera);
    RUN(audio);
    RUN(automation);
    RUN(data);
    RUN(images);
    RUN(materials);
    return TEST_RESULT();
}
