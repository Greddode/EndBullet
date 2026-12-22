// Pack files: writing and reading back, damage, mounting, the VFS order (packs before disk)
// and raylib's loaders reading through the callbacks. No window needed.
#include "test.h"
#include "test_files.h"
#include "engine/pack.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_pack_tmp"

static int errors_logged;
static void count_errors(LogLevel level, const char *text, void *user) {
    (void)text; (void)user;
    if (level == LOG_LEVEL_ERROR) errors_logged++;
}

static unsigned char *make_bytes(size_t n, uint32_t seed, bool compressible) {
    unsigned char *b = malloc(n ? n : 1);
    uint32_t x = seed * 2654435761u + 1;
    for (size_t i = 0; i < n; i++) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        b[i] = compressible ? (unsigned char)("abcabcabd"[i % 9] + (i % 1000 == 0)) : (unsigned char)x;
    }
    return b;
}

static unsigned char *read_disk(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)len + 1);
    if (fread(b, 1, (size_t)len, f) != (size_t)len) len = 0;
    fclose(f);
    *n = (size_t)len;
    return b;
}

static void write_disk(const char *path, const void *b, size_t n) { put_file(path, b, n); }

#define NFILES 200

static size_t size_of(int i) { return i == 0 ? 0 : (size_t)(i * 997 % 70000) + (i % 3 == 0 ? 100000 : 0); }

static void write_big_pack(const char *path, bool compress) {
    PackWriter *w = PackWriter_Begin(path);
    CHECK(w != NULL);
    for (int i = 0; i < NFILES; i++) {
        char name[64];
        snprintf(name, sizeof name, "dir%d/sub/file_%03d.bin", i % 7, i);
        size_t n = size_of(i);
        unsigned char *b = make_bytes(n, (uint32_t)i, i % 2 == 0);
        CHECK(PackWriter_AddData(w, name, b, n, compress));
        free(b);
    }
    CHECK(PackWriter_Finish(w));
}

TEST(round_trip_many_files) {
    for (int pass = 0; pass < 2; pass++) {
        bool compress = pass == 1;
        write_big_pack(DIR "/many.pak", compress);
        CHECK(!FileExists(DIR "/many.pak.tmp"));
        Pack *p = Pack_Open(DIR "/many.pak");
        CHECK(p != NULL);
        if (!p) return;
        CHECK_EQ_INT(Pack_Count(p), NFILES);
        uint64_t total = 0, stored_total = 0;
        for (int i = 0; i < NFILES; i++) {
            char name[64];
            snprintf(name, sizeof name, "dir%d/sub/file_%03d.bin", i % 7, i);
            int e = Pack_Find(p, name);
            CHECK(e >= 0);
            size_t n = 12345;
            unsigned char *got = Pack_Read(p, e, &n);
            unsigned char *want = make_bytes(size_of(i), (uint32_t)i, i % 2 == 0);
            CHECK(got != NULL);
            CHECK_EQ_INT(n, size_of(i));
            CHECK(got && memcmp(got, want, n) == 0);
            CHECK(got && got[n] == 0);                            // always zero-terminated
            uint64_t sz, st;
            Pack_EntrySize(p, e, &sz, &st);
            total += sz; stored_total += st;
            if (!compress) CHECK(sz == st);
            free(want);
            Pack_Free(got);
        }
        if (compress) CHECK(stored_total < total * 3 / 4);       // half the files compress well
        CHECK(Pack_Find(p, "dir0/sub/nope.bin") == -1);
        CHECK(Pack_Find(p, "./dir0//sub/file_000.bin") >= 0);     // same path, written loosely
        // sorted listing
        for (int i = 1; i < Pack_Count(p); i++) CHECK(strcmp(Pack_EntryPath(p, i - 1), Pack_EntryPath(p, i)) < 0);
        Pack_Close(p);
    }
}

TEST(empty_and_tiny) {
    PackWriter *w = PackWriter_Begin(DIR "/small.pak");
    CHECK(PackWriter_AddData(w, "empty.txt", NULL, 0, true));
    CHECK(PackWriter_AddData(w, "one.txt", "x", 1, true));
    CHECK(!PackWriter_AddData(w, "one.txt", "y", 1, true));      // twice
    CHECK(!PackWriter_AddData(w, "../escape.txt", "y", 1, true));
    CHECK(!PackWriter_AddData(w, "/abs.txt", "y", 1, true));
    CHECK(!PackWriter_AddData(w, "C:/abs.txt", "y", 1, true));
    CHECK(PackWriter_Error(w)[0] != '\0');
    CHECK(PackWriter_Finish(w));
    Pack *p = Pack_Open(DIR "/small.pak");
    CHECK(p && Pack_Count(p) == 2);
    size_t n = 99;
    unsigned char *d = Pack_Read(p, Pack_Find(p, "empty.txt"), &n);
    CHECK(d != NULL && n == 0 && d[0] == 0);
    Pack_Free(d);
    Pack_Close(p);

    w = PackWriter_Begin(DIR "/none.pak");                      // no files at all
    CHECK(PackWriter_Finish(w));
    p = Pack_Open(DIR "/none.pak");
    CHECK(p && Pack_Count(p) == 0);
    Pack_Close(p);

    w = PackWriter_Begin(DIR "/aborted.pak");
    PackWriter_AddData(w, "a", "a", 1, false);
    PackWriter_Abort(w);
    CHECK(!FileExists(DIR "/aborted.pak") && !FileExists(DIR "/aborted.pak.tmp"));
}

TEST(damage_is_refused) {
    write_big_pack(DIR "/good.pak", true);
    size_t n;
    unsigned char *good = read_disk(DIR "/good.pak", &n);
    CHECK(good && n > 1000);
    if (!good) return;
    int before = errors_logged;

    // cut short at many lengths: never opens
    size_t cuts[] = { 0, 1, 10, 39, 40, 41, n / 2, n - 100, n - 1 };
    for (size_t i = 0; i < sizeof cuts / sizeof *cuts; i++) {
        write_disk(DIR "/bad.pak", good, cuts[i]);
        Pack *p = Pack_Open(DIR "/bad.pak");
        CHECK(p == NULL);
        Pack_Close(p);
    }
    // one flipped byte in the header or the table: never opens
    for (size_t at = 0; at < 40; at++) {
        good[at] ^= 0x5A;
        write_disk(DIR "/bad.pak", good, n);
        good[at] ^= 0x5A;
        Pack *p = Pack_Open(DIR "/bad.pak");
        CHECK(p == NULL);
        Pack_Close(p);
    }
    for (size_t k = 0; k < 64; k++) {
        size_t at = n - 1 - k * 37;
        good[at] ^= 0x01;
        write_disk(DIR "/bad.pak", good, n);
        good[at] ^= 0x01;
        Pack *p = Pack_Open(DIR "/bad.pak");
        CHECK(p == NULL);
        Pack_Close(p);
    }
    // a flipped byte in file data: opens, and that file fails to read (the rest are fine)
    good[60] ^= 0xFF;
    write_disk(DIR "/bad.pak", good, n);
    good[60] ^= 0xFF;
    Pack *p = Pack_Open(DIR "/bad.pak");
    CHECK(p != NULL);
    int failed = 0;
    for (int i = 0; p && i < Pack_Count(p); i++) {
        size_t m;
        unsigned char *d = Pack_Read(p, i, &m);
        if (!d) failed++;
        Pack_Free(d);
    }
    CHECK_EQ_INT(failed, 1);
    Pack_Close(p);
    // not a pack at all
    write_disk(DIR "/bad.pak", "hello, this is not a pack at all.........................", 56);
    CHECK(Pack_Open(DIR "/bad.pak") == NULL);
    CHECK(Pack_Open(DIR "/missing.pak") == NULL);
    CHECK(!Pack_Mount(DIR "/bad.pak", NULL));
    CHECK(errors_logged > before);
    free(good);
}

TEST(vfs_prefers_packs) {
    // On disk: a.txt, b.txt. In the pack: a.txt (different), c.txt, model folder files.
    put_text(DIR "/root/a.txt", "disk a");
    put_text(DIR "/root/b.txt", "disk b");
    PackWriter *w = PackWriter_Begin(DIR "/vfs.pak");
    CHECK(PackWriter_AddData(w, "a.txt", "pack a", 6, false));
    CHECK(PackWriter_AddData(w, "c.txt", "pack c", 6, true));
    CHECK(PackWriter_AddData(w, "sub/d.txt", "pack d", 6, false));
    CHECK(PackWriter_Finish(w));

    CHECK(!VirtualFiles_Exists(DIR "/root/c.txt"));
    CHECK(Pack_Mount(DIR "/vfs.pak", DIR "/root"));
    CHECK_EQ_INT(Pack_MountedCount(), 1);

    char *t = VirtualFiles_ReadText(DIR "/root/a.txt");
    CHECK(t && strcmp(t, "pack a") == 0);                      // the pack wins over disk
    VirtualFiles_Free(t);
    t = VirtualFiles_ReadText(DIR "/root/b.txt");
    CHECK(t && strcmp(t, "disk b") == 0);                      // not packed: disk
    VirtualFiles_Free(t);
    t = VirtualFiles_ReadText(DIR "/root/./sub/../c.txt");
    CHECK(t && strcmp(t, "pack c") == 0);
    VirtualFiles_Free(t);
    CHECK(VirtualFiles_Exists(DIR "/root/sub/d.txt"));
    CHECK(VirtualFiles_IsPacked(DIR "/root/sub/d.txt"));
    CHECK(!VirtualFiles_IsPacked(DIR "/root/b.txt"));
    CHECK(!VirtualFiles_Exists(DIR "/root/sub/e.txt"));
    CHECK(!VirtualFiles_Exists(DIR "/root/sub"));                      // folders are not files
    CHECK_EQ_INT(VirtualFiles_FileSize(DIR "/root/c.txt"), 6);
    CHECK(VirtualFiles_ModTime(DIR "/root/c.txt") != 0);
    CHECK(!VirtualFiles_Exists(DIR "/c.txt"));                         // only under its mount folder

    // A second pack mounted later overrides the first
    w = PackWriter_Begin(DIR "/patch.pak");
    CHECK(PackWriter_AddData(w, "c.txt", "patched", 7, false));
    CHECK(PackWriter_Finish(w));
    CHECK(Pack_Mount(DIR "/patch.pak", DIR "/root"));
    t = VirtualFiles_ReadText(DIR "/root/c.txt");
    CHECK(t && strcmp(t, "patched") == 0);
    VirtualFiles_Free(t);
    CHECK(Pack_Unmount(DIR "/patch.pak"));
    t = VirtualFiles_ReadText(DIR "/root/c.txt");
    CHECK(t && strcmp(t, "pack c") == 0);
    VirtualFiles_Free(t);

    // Through raylib's own loaders (the callbacks Pack_Mount installed)
    char *rt = LoadFileText(DIR "/root/c.txt");
    CHECK(rt && strcmp(rt, "pack c") == 0);
    UnloadFileText(rt);
    int n = 0;
    unsigned char *rd = LoadFileData(DIR "/root/sub/d.txt", &n);
    CHECK(rd && n == 6 && memcmp(rd, "pack d", 6) == 0);
    UnloadFileData(rd);
    rd = LoadFileData(DIR "/root/b.txt", &n);                  // disk still works through them
    CHECK(rd && n == 6 && memcmp(rd, "disk b", 6) == 0);
    UnloadFileData(rd);
    CHECK(LoadFileData(DIR "/root/none.txt", &n) == NULL && n == 0);

    Pack_UnmountAll();
    CHECK_EQ_INT(Pack_MountedCount(), 0);
    t = VirtualFiles_ReadText(DIR "/root/a.txt");
    CHECK(t && strcmp(t, "disk a") == 0);
    VirtualFiles_Free(t);
}

TEST(raylib_images_and_json_from_pack) {
    // An image (written by raylib to disk first) loads from the pack only
    Image img = GenImageChecked(16, 8, 4, 4, RED, BLUE);
    CHECK(ExportImage(img, DIR "/tex.png"));
    UnloadImage(img);
    PackWriter *w = PackWriter_Begin(DIR "/img.pak");
    CHECK(PackWriter_AddFile(w, "textures/tex.png", DIR "/tex.png", true));
    cJSON *j = cJSON_Parse("{\"a\":[1,2.5,\"x\"],\"b\":{}}");
    char *text = cJSON_PrintUnformatted(j);
    CHECK(PackWriter_AddData(w, "data/a.json", text, strlen(text), true));
    cJSON_free(text);
    CHECK(PackWriter_Finish(w));
    remove(DIR "/tex.png");
    CHECK(Pack_Mount(DIR "/img.pak", DIR "/virtual"));        // a folder that does not exist
    Image back = LoadImage(DIR "/virtual/textures/tex.png");
    CHECK(back.width == 16 && back.height == 8);
    UnloadImage(back);
    cJSON *jb = VirtualFiles_LoadJSON(DIR "/virtual/data/a.json");
    CHECK(jb && cJSON_Compare(j, jb, true));
    cJSON_Delete(jb);
    cJSON_Delete(j);
    Pack_UnmountAll();
}

TEST(crc_known_value) {
    CHECK(Pack_Crc32(0, "123456789", 9) == 0xCBF43926u);
    CHECK(Pack_Crc32(Pack_Crc32(0, "1234", 4), "56789", 5) == 0xCBF43926u);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Log_SetHook(count_errors, NULL);
    RUN(crc_known_value);
    RUN(round_trip_many_files);
    RUN(empty_and_tiny);
    RUN(damage_is_refused);
    RUN(vfs_prefers_packs);
    RUN(raylib_images_and_json_from_pack);
    Log_SetHook(NULL, NULL);
    Pack_UnmountAll();
    VirtualFiles_RemoveRaylibCallbacks();
    remove_tree(DIR);
    return TEST_RESULT();
}
