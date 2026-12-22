#include "engine/pack.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "core/path_util.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC        "EBPK"
#define HEADER_BYTES 40
#define ENTRY_FIXED  (2 + 2 + 8 + 8 + 8 + 4 + 4)      // an entry without its path
#define METHOD_STORE 0
#define METHOD_DEFLATE 1
#define MAX_MOUNTS   64

// ---------- Little helpers ----------

uint32_t Pack_Crc32(uint32_t crc, const void *data, size_t size) {
    static uint32_t table[256];
    static int ready;                       // racing first calls build the same table
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = 1;
    }
    const unsigned char *p = data;
    crc = ~crc;
    for (size_t i = 0; i < size; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static void put_le(unsigned char *p, uint64_t v, int n) {
    for (int i = 0; i < n; i++) p[i] = (unsigned char)(v >> (8 * i));
}

static uint64_t get_le(const unsigned char *p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static bool file_seek(FILE *f, uint64_t pos) {
#ifdef _WIN32
    return pos <= (uint64_t)INT64_MAX && _fseeki64(f, (long long)pos, SEEK_SET) == 0;
#else
    return pos <= (uint64_t)INT64_MAX && fseeko(f, (off_t)pos, SEEK_SET) == 0;
#endif
}

static long long file_size(FILE *f) {
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0) return -1;
    long long n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0) return -1;
    long long n = (long long)ftello(f);
#endif
    rewind(f);
    return n;
}

void Pack_Free(void *data) { if (data) MemFree(data); }

// ---------- Writing ----------

typedef struct {
    char    *path;
    uint8_t  method;
    uint64_t offset, stored, size;
    uint32_t crc, stored_crc;
} Entry;

struct PackWriter {
    FILE    *f;
    char    *path, *tmp;
    Entry   *entries;
    int      count, cap;
    uint64_t pos;
    char     error[256];
};

static void writer_fail(PackWriter *w, const char *fmt, const char *arg) {
    if (snprintf(w->error, sizeof w->error, fmt, arg) >= (int)sizeof w->error)
        memcpy(w->error + sizeof w->error - 4, "...", 4);  // a long path: keep the message, mark the cut
    Log_Error("Pack: %s", w->error);
}

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *d = malloc(n + 1);
    if (d) memcpy(d, s, n + 1);
    return d;
}

PackWriter *PackWriter_Begin(const char *path) {
    if (!path || !path[0]) return NULL;
    PackWriter *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->path = dup_str(path);
    w->tmp = malloc(strlen(path) + 5);
    if (!w->path || !w->tmp) { free(w->path); free(w->tmp); free(w); return NULL; }
    sprintf(w->tmp, "%s.tmp", path);
    w->f = fopen(w->tmp, "wb");
    if (!w->f) {
        Log_Error("Pack: cannot write %s", w->tmp);
        free(w->path); free(w->tmp); free(w);
        return NULL;
    }
    unsigned char header[HEADER_BYTES] = { 0 };          // the real one is written by Finish
    if (fwrite(header, 1, sizeof header, w->f) != sizeof header) {
        Log_Error("Pack: cannot write %s", w->tmp);
        PackWriter_Abort(w);
        return NULL;
    }
    w->pos = HEADER_BYTES;
    return w;
}

const char *PackWriter_Error(const PackWriter *w) { return w ? w->error : "no writer"; }

bool PackWriter_AddData(PackWriter *w, const char *pack_path, const void *data, size_t size, bool compress) {
    if (!w) return false;
    w->error[0] = '\0';
    char path[PACK_PATH_MAX];
    if (!pack_path || !Path_PackName(pack_path, path, sizeof path)) {
        writer_fail(w, "bad path inside a pack: \"%s\"", pack_path ? pack_path : "(null)");
        return false;
    }
    for (int i = 0; i < w->count; i++)
        if (strcmp(w->entries[i].path, path) == 0) { writer_fail(w, "\"%s\" added twice", path); return false; }
    if (size && !data) { writer_fail(w, "no data for \"%s\"", path); return false; }
    if (w->count == w->cap) {
        int cap = w->cap ? w->cap * 2 : 64;
        Entry *e = realloc(w->entries, sizeof *e * (size_t)cap);
        if (!e) { writer_fail(w, "out of memory adding \"%s\"", path); return false; }
        w->entries = e;
        w->cap = cap;
    }

    Entry e = { 0 };
    e.size = size;
    e.crc = Pack_Crc32(0, data, size);
    const void *out = data;
    size_t out_size = size;
    unsigned char *packed = NULL;
    if (compress && size >= 64 && size <= PACK_MAX_DEFLATE) {
        int n = 0;
        packed = CompressData(data, (int)size, &n);
        if (packed && n > 0 && (size_t)n < size - size / 20) {     // keep it only if it saves 5%
            out = packed;
            out_size = (size_t)n;
            e.method = METHOD_DEFLATE;
        }
    }
    e.offset = w->pos;
    e.stored = out_size;
    e.stored_crc = Pack_Crc32(0, out, out_size);
    bool ok = out_size == 0 || fwrite(out, 1, out_size, w->f) == out_size;
    if (packed) MemFree(packed);
    if (!ok) { writer_fail(w, "writing \"%s\" failed (disk full?)", path); return false; }
    e.path = dup_str(path);
    if (!e.path) { writer_fail(w, "out of memory adding \"%s\"", path); return false; }
    w->pos += out_size;
    w->entries[w->count++] = e;
    return true;
}

bool PackWriter_AddFile(PackWriter *w, const char *pack_path, const char *disk_path, bool compress) {
    if (!w) return false;
    FILE *f = disk_path ? fopen(disk_path, "rb") : NULL;
    if (!f) { writer_fail(w, "cannot open %s", disk_path ? disk_path : "(null)"); return false; }
    long long n = file_size(f);
    unsigned char *buf = n >= 0 && (unsigned long long)n < (size_t)-1 ? malloc((size_t)n + 1) : NULL;
    bool ok = buf && fread(buf, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (!ok) { free(buf); writer_fail(w, "cannot read %s", disk_path); return false; }
    ok = PackWriter_AddData(w, pack_path, buf, (size_t)n, compress);
    free(buf);
    return ok;
}

static int cmp_entry_strict(const void *a, const void *b) {
    return strcmp(((const Entry *)a)->path, ((const Entry *)b)->path);
}

static void writer_free(PackWriter *w) {
    for (int i = 0; i < w->count; i++) free(w->entries[i].path);
    free(w->entries);
    free(w->path);
    free(w->tmp);
    free(w);
}

void PackWriter_Abort(PackWriter *w) {
    if (!w) return;
    if (w->f) fclose(w->f);
    remove(w->tmp);
    writer_free(w);
}

bool PackWriter_Finish(PackWriter *w) {
    if (!w) return false;
    qsort(w->entries, (size_t)w->count, sizeof *w->entries, cmp_entry_strict);
    size_t toc_size = 0;
    for (int i = 0; i < w->count; i++) toc_size += ENTRY_FIXED + strlen(w->entries[i].path);
    unsigned char *toc = malloc(toc_size ? toc_size : 1);
    if (!toc) { writer_fail(w, "out of memory writing %s", w->path); PackWriter_Abort(w); return false; }
    unsigned char *p = toc;
    for (int i = 0; i < w->count; i++) {
        const Entry *e = &w->entries[i];
        size_t n = strlen(e->path);
        put_le(p, n, 2); p += 2;
        memcpy(p, e->path, n); p += n;
        p[0] = e->method; p[1] = 0; p += 2;
        put_le(p, e->offset, 8); p += 8;
        put_le(p, e->stored, 8); p += 8;
        put_le(p, e->size, 8); p += 8;
        put_le(p, e->crc, 4); p += 4;
        put_le(p, e->stored_crc, 4); p += 4;
    }
    unsigned char header[HEADER_BYTES];
    memcpy(header, MAGIC, 4);
    put_le(header + 4, PACK_VERSION, 4);
    put_le(header + 8, 0, 4);
    put_le(header + 12, (uint64_t)w->count, 4);
    put_le(header + 16, w->pos, 8);
    put_le(header + 24, toc_size, 8);
    put_le(header + 32, Pack_Crc32(0, toc, toc_size), 4);
    put_le(header + 36, Pack_Crc32(0, header, 36), 4);

    bool ok = fwrite(toc, 1, toc_size, w->f) == toc_size;
    free(toc);
    ok = ok && file_seek(w->f, 0) && fwrite(header, 1, sizeof header, w->f) == sizeof header;
    ok = (fflush(w->f) == 0) && ok;
    ok = (fclose(w->f) == 0) && ok;
    w->f = NULL;
    if (!ok) { writer_fail(w, "writing %s failed (disk full?)", w->tmp); PackWriter_Abort(w); return false; }
    if (rename(w->tmp, w->path) != 0) {
        remove(w->path);                                 // Windows: rename() will not replace a file
        if (rename(w->tmp, w->path) != 0) {
            writer_fail(w, "could not rename %s", w->tmp);
            PackWriter_Abort(w);
            return false;
        }
    }
    writer_free(w);
    return true;
}

// ---------- Reading ----------

struct Pack {
    char    *file;          // the pack file on disk
    Entry   *entries;       // sorted by Path_Compare
    int      count;
    long     mtime;
};

static int cmp_entry(const void *a, const void *b) {
    return Path_Compare(((const Entry *)a)->path, ((const Entry *)b)->path);
}

static void pack_free(Pack *p) {
    if (!p) return;
    for (int i = 0; i < p->count; i++) free(p->entries[i].path);
    free(p->entries);
    free(p->file);
    free(p);
}

void Pack_Close(Pack *p) { pack_free(p); }

static Pack *pack_damaged(Pack *p, FILE *f, unsigned char *toc, const char *path, const char *why) {
    Log_Error("Pack: %s is damaged or not a pack (%s)", path, why);
    if (f) fclose(f);
    free(toc);
    pack_free(p);
    return NULL;
}

Pack *Pack_Open(const char *path) {
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) { Log_Error("Pack: cannot open %s", path); return NULL; }
    Pack *p = calloc(1, sizeof *p);
    if (!p || !(p->file = dup_str(path))) { fclose(f); free(p); return NULL; }
    long long fsize = file_size(f);
    unsigned char h[HEADER_BYTES];
    if (fsize < HEADER_BYTES || fread(h, 1, sizeof h, f) != sizeof h) return pack_damaged(p, f, NULL, path, "too short");
    if (memcmp(h, MAGIC, 4) != 0) return pack_damaged(p, f, NULL, path, "no EBPK mark");
    if (Pack_Crc32(0, h, 36) != (uint32_t)get_le(h + 36, 4)) return pack_damaged(p, f, NULL, path, "header checksum");
    if (get_le(h + 4, 4) != PACK_VERSION) {
        Log_Error("Pack: %s is version %u; this engine reads version %d", path, (unsigned)get_le(h + 4, 4), PACK_VERSION);
        fclose(f); pack_free(p);
        return NULL;
    }
    uint64_t count = get_le(h + 12, 4), toc_off = get_le(h + 16, 8), toc_size = get_le(h + 24, 8);
    if (toc_off < HEADER_BYTES || toc_off > (uint64_t)fsize || toc_size != (uint64_t)fsize - toc_off)
        return pack_damaged(p, f, NULL, path, "table out of bounds");
    if (count > toc_size / ENTRY_FIXED) return pack_damaged(p, f, NULL, path, "file count");
    unsigned char *toc = malloc(toc_size ? (size_t)toc_size : 1);
    if (!toc) return pack_damaged(p, f, NULL, path, "out of memory");
    if (!file_seek(f, toc_off) || fread(toc, 1, (size_t)toc_size, f) != (size_t)toc_size)
        return pack_damaged(p, f, toc, path, "cannot read the table");
    fclose(f);
    f = NULL;
    if (Pack_Crc32(0, toc, (size_t)toc_size) != (uint32_t)get_le(h + 32, 4))
        return pack_damaged(p, f, toc, path, "table checksum");

    p->entries = calloc(count ? (size_t)count : 1, sizeof *p->entries);
    if (!p->entries) return pack_damaged(p, f, toc, path, "out of memory");
    const unsigned char *q = toc, *end = toc + toc_size;
    for (uint64_t i = 0; i < count; i++) {
        if ((size_t)(end - q) < 2) return pack_damaged(p, f, toc, path, "table cut short");
        size_t n = (size_t)get_le(q, 2);
        q += 2;
        if ((size_t)(end - q) < n + ENTRY_FIXED - 2) return pack_damaged(p, f, toc, path, "table cut short");
        char name[PACK_PATH_MAX], clean[PACK_PATH_MAX];
        if (n == 0 || n >= sizeof name) return pack_damaged(p, f, toc, path, "bad path");
        memcpy(name, q, n);
        name[n] = '\0';
        q += n;
        if (strlen(name) != n || !Path_PackName(name, clean, sizeof clean) || strcmp(clean, name) != 0)
            return pack_damaged(p, f, toc, path, "bad path");
        Entry e = { 0 };
        e.method = q[0];
        e.offset = get_le(q + 2, 8);
        e.stored = get_le(q + 10, 8);
        e.size = get_le(q + 18, 8);
        e.crc = (uint32_t)get_le(q + 26, 4);
        e.stored_crc = (uint32_t)get_le(q + 30, 4);
        q += ENTRY_FIXED - 2;
        bool bad = e.offset < HEADER_BYTES || e.offset > toc_off || e.stored > toc_off - e.offset ||
                   (e.method == METHOD_STORE && e.stored != e.size) ||
                   (e.method == METHOD_DEFLATE && (e.size > PACK_MAX_DEFLATE || e.size == 0)) ||
                   e.method > METHOD_DEFLATE;
        if (bad) return pack_damaged(p, f, toc, path, "bad entry");
        if (!(e.path = dup_str(name))) return pack_damaged(p, f, toc, path, "out of memory");
        p->entries[p->count++] = e;
    }
    if (q != end) return pack_damaged(p, f, toc, path, "table has extra bytes");
    free(toc);
    qsort(p->entries, (size_t)p->count, sizeof *p->entries, cmp_entry);
    for (int i = 1; i < p->count; i++)
        if (Path_Compare(p->entries[i - 1].path, p->entries[i].path) == 0)
            return pack_damaged(p, NULL, NULL, path, "a path appears twice");
    p->mtime = GetFileModTime(path);
    return p;
}

int Pack_Count(const Pack *p) { return p ? p->count : 0; }

const char *Pack_EntryPath(const Pack *p, int i) {
    return p && i >= 0 && i < p->count ? p->entries[i].path : NULL;
}

void Pack_EntrySize(const Pack *p, int i, uint64_t *size, uint64_t *stored) {
    bool ok = p && i >= 0 && i < p->count;
    if (size) *size = ok ? p->entries[i].size : 0;
    if (stored) *stored = ok ? p->entries[i].stored : 0;
}

int Pack_Find(const Pack *p, const char *pack_path) {
    char key[PACK_PATH_MAX];
    if (!p || !pack_path || !Path_PackName(pack_path, key, sizeof key)) return -1;
    int lo = 0, hi = p->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = Path_Compare(p->entries[mid].path, key);
        if (c == 0) return mid;
        if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

unsigned char *Pack_Read(const Pack *p, int i, size_t *size) {
    if (size) *size = 0;
    if (!p || i < 0 || i >= p->count) return NULL;
    const Entry *e = &p->entries[i];
    if (e->stored >= (uint64_t)0x7FFFFFFF) {
        Log_Error("Pack: %s in %s is too big to read", e->path, p->file);
        return NULL;
    }
    FILE *f = fopen(p->file, "rb");
    if (!f) { Log_Error("Pack: cannot open %s", p->file); return NULL; }
    unsigned char *buf = MemAlloc((unsigned int)e->stored + 1);
    bool ok = buf && file_seek(f, e->offset) && fread(buf, 1, (size_t)e->stored, f) == (size_t)e->stored;
    fclose(f);
    if (!ok || Pack_Crc32(0, buf, (size_t)e->stored) != e->stored_crc) {
        Log_Error("Pack: %s in %s is damaged", e->path, p->file);
        Pack_Free(buf);
        return NULL;
    }
    if (e->method == METHOD_DEFLATE) {
        int n = 0;
        unsigned char *out = DecompressData(buf, (int)e->stored, &n);
        Pack_Free(buf);
        unsigned char *grown = out && n >= 0 && (uint64_t)n == e->size ? MemRealloc(out, (unsigned int)n + 1) : NULL;
        if (!grown) {
            if (out) MemFree(out);
            Log_Error("Pack: %s in %s does not inflate", e->path, p->file);
            return NULL;
        }
        buf = grown;
    }
    buf[e->size] = '\0';
    if (Pack_Crc32(0, buf, (size_t)e->size) != e->crc) {
        Log_Error("Pack: %s in %s is damaged", e->path, p->file);
        Pack_Free(buf);
        return NULL;
    }
    if (size) *size = (size_t)e->size;
    return buf;
}

// ---------- Mounting ----------

typedef struct {
    Pack *pack;
    char  folder[PATH_UTIL_MAX];     // normalized, absolute
    char  file[PATH_UTIL_MAX];       // normalized pack path, for Unmount
} Mount;

static Mount mounts[MAX_MOUNTS];
static int   mount_count;

bool Pack_Mount(const char *pak_path, const char *mount_folder) {
    if (!pak_path) return false;
    if (mount_count == MAX_MOUNTS) { Log_Error("Pack: too many packs mounted (%d)", MAX_MOUNTS); return false; }
    Mount m = { 0 };
    char folder[PATH_UTIL_MAX];
    if (mount_folder) snprintf(folder, sizeof folder, "%s", mount_folder);
    else Path_Parent(pak_path, folder, sizeof folder);
    if (!Path_Normalize(folder, m.folder, sizeof m.folder) || !Path_Normalize(pak_path, m.file, sizeof m.file)) {
        Log_Error("Pack: path too long: %s", pak_path);
        return false;
    }
    m.pack = Pack_Open(pak_path);
    if (!m.pack) return false;
    mounts[mount_count++] = m;
    VirtualFiles_InstallRaylibCallbacks();
    Log_Info("Pack: mounted %s at %s (%d files)", pak_path, m.folder, m.pack->count);
    return true;
}

bool Pack_Unmount(const char *pak_path) {
    char key[PATH_UTIL_MAX];
    if (!pak_path || !Path_Normalize(pak_path, key, sizeof key)) return false;
    for (int i = mount_count - 1; i >= 0; i--) {
        if (Path_Compare(mounts[i].file, key) != 0) continue;
        Pack_Close(mounts[i].pack);
        memmove(&mounts[i], &mounts[i + 1], sizeof *mounts * (size_t)(mount_count - i - 1));
        mount_count--;
        return true;
    }
    return false;
}

void Pack_UnmountAll(void) {
    for (int i = 0; i < mount_count; i++) Pack_Close(mounts[i].pack);
    mount_count = 0;
}

int Pack_MountedCount(void) { return mount_count; }

static int cmp_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

int Pack_MountNextToProgram(void) {
    const char *dir = GetApplicationDirectory();
    if (!dir || !dir[0]) return 0;
    FilePathList files = LoadDirectoryFilesEx(dir, ".pak", false);
    qsort(files.paths, files.count, sizeof *files.paths, cmp_name);
    int n = 0;
    for (unsigned i = 0; i < files.count; i++)
        if (Pack_Mount(files.paths[i], dir)) n++;
    UnloadDirectoryFiles(files);
    return n;
}

// The mount and entry that hold a disk path, newest mount first.
static bool locate(const char *path, int *mount, int *entry) {
    if (!mount_count || !path || !path[0]) return false;
    char full[PATH_UTIL_MAX];
    if (!Path_Normalize(path, full, sizeof full)) return false;
    for (int i = mount_count - 1; i >= 0; i--) {
        const char *rel = Path_Under(full, mounts[i].folder);
        if (!rel || !rel[0]) continue;
        int e = Pack_Find(mounts[i].pack, rel);
        if (e >= 0) { *mount = i; *entry = e; return true; }
    }
    return false;
}

bool Pack_MountedHas(const char *path, uint64_t *size) {
    int m, e;
    if (!locate(path, &m, &e)) return false;
    if (size) *size = mounts[m].pack->entries[e].size;
    return true;
}

unsigned char *Pack_MountedRead(const char *path, size_t *size) {
    int m, e;
    if (size) *size = 0;
    if (!locate(path, &m, &e)) return NULL;
    return Pack_Read(mounts[m].pack, e, size);
}

long Pack_MountedTime(const char *path) {
    int m, e;
    if (!locate(path, &m, &e)) return 0;
    return mounts[m].pack->mtime ? mounts[m].pack->mtime : 1;
}
