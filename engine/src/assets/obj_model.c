#include "assets/obj_model.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "core/path_util.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float *d; size_t n, cap; } Floats;          // n floats used

static bool push(Floats *a, const float *v, size_t k) {
    if (a->n + k > a->cap) {
        size_t cap = a->cap ? a->cap * 2 : 1024;
        while (cap < a->n + k) cap *= 2;
        float *d = realloc(a->d, cap * sizeof *d);
        if (!d) return false;
        a->d = d;
        a->cap = cap;
    }
    memcpy(a->d + a->n, v, k * sizeof *v);
    a->n += k;
    return true;
}

typedef struct {
    char   name[64];
    Color  color;
    char   texture[PATH_UTIL_MAX];   // full path, "" for none
    Floats pos, uv, nrm;             // its triangles' corners
} ObjMaterial;

typedef struct {
    ObjMaterial *m;
    int          count, cap;
} Materials;

static int add_material(Materials *ms, const char *name) {
    if (ms->count == ms->cap) {
        int cap = ms->cap ? ms->cap * 2 : 8;
        ObjMaterial *m = realloc(ms->m, sizeof *m * (size_t)cap);
        if (!m) return -1;
        ms->m = m;
        ms->cap = cap;
    }
    ObjMaterial *m = &ms->m[ms->count];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", name);
    m->color = WHITE;
    return ms->count++;
}

static int find_material(Materials *ms, const char *name) {
    for (int i = 0; i < ms->count; i++) if (strcmp(ms->m[i].name, name) == 0) return i;
    return add_material(ms, name);
}

// The rest of the line from s, trimmed, into out
static void rest_of_line(const char *s, char *out, size_t cap) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strcspn(s, "\r\n");
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

static bool keyword(const char *line, const char *word, const char **rest) {
    size_t n = strlen(word);
    if (strncmp(line, word, n) != 0 || (line[n] != ' ' && line[n] != '\t')) return false;
    *rest = line + n;
    return true;
}

// Up to max numbers from the start of s, like sscanf("%f %f %f"), but with strtof: sscanf measures the whole rest of the
// text first, so a file of 500,000 triangles in one buffer took time by the square of its size
static int read_floats(const char *s, float *out, int max) {
    int n = 0;
    while (n < max) {
        char *end;
        float f = strtof(s, &end);
        if (end == s) break;
        out[n++] = f;
        s = end;
    }
    return n;
}

static unsigned char unit_byte(float v) { return (unsigned char)(Clamp(v, 0, 1) * 255.0f + 0.5f); }

static void read_mtl(Materials *ms, const char *path) {
    char *text = VirtualFiles_ReadText(path);
    if (!text) { Log_Error("OBJ: no material file %s", path); return; }
    char dir[PATH_UTIL_MAX];
    Path_Parent(path, dir, sizeof dir);
    ObjMaterial *cur = NULL;
    for (char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        while (*line == ' ' || *line == '\t') line++;
        const char *r;
        char word[PATH_UTIL_MAX];
        if (keyword(line, "newmtl", &r)) {
            rest_of_line(r, word, sizeof word);
            int i = find_material(ms, word);
            cur = i >= 0 ? &ms->m[i] : NULL;
        } else if (!cur) {
            continue;
        } else if (keyword(line, "Kd", &r)) {
            float c[3] = { 1, 1, 1 };
            if (sscanf(r, "%f %f %f", &c[0], &c[1], &c[2]) == 3)
                cur->color = (Color){ unit_byte(c[0]), unit_byte(c[1]), unit_byte(c[2]), cur->color.a };
        } else if (keyword(line, "d", &r)) {
            cur->color.a = unit_byte(strtof(r, NULL));
        } else if (keyword(line, "Tr", &r)) {
            cur->color.a = unit_byte(1.0f - strtof(r, NULL));
        } else if (keyword(line, "map_Kd", &r)) {
            rest_of_line(r, word, sizeof word);
            const char *file = strrchr(word, ' ');           // options may come first: the path is last
            file = file ? file + 1 : word;
            for (char *c = (char *)file; *c; c++) if (*c == '\\') *c = '/';
            bool absolute = file[0] == '/' || (file[0] && file[1] == ':');
            snprintf(cur->texture, sizeof cur->texture, absolute ? "%s%s" : "%s/%s", absolute ? "" : dir, file);
        }
    }
    VirtualFiles_Free(text);
}

// One face corner "v", "v/t", "v//n" or "v/t/n" as 0-based indices (-1: absent)
static const char *corner(const char *s, size_t nv, size_t nt, size_t nn, long out[3]) {
    size_t counts[3] = { nv, nt, nn };
    out[0] = out[1] = out[2] = -1;
    for (int k = 0; k < 3; k++) {
        char *end;
        long i = strtol(s, &end, 10);
        if (end != s) {
            i = i > 0 ? i - 1 : (long)counts[k] + i;      // negative: from the end
            out[k] = i >= 0 && (size_t)i < counts[k] ? i : -1;
            s = end;
        }
        if (*s != '/') break;
        s++;
    }
    return s;
}

static Texture2D texture_for(const char *path, char (*paths)[PATH_UTIL_MAX], Texture2D *loaded, int *count, int max) {
    for (int i = 0; i < *count; i++) if (strcmp(paths[i], path) == 0) return loaded[i];
    Texture2D tex = { 0 };
    size_t n = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &n);
    if (data) {
        const char *ext = strrchr(path, '.');
        Image img = LoadImageFromMemory(ext ? ext : ".png", data, (int)n);
        VirtualFiles_Free(data);
        if (img.data) {
            tex = LoadTextureFromImage(img);
            UnloadImage(img);
            if (tex.id) { GenTextureMipmaps(&tex); SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR); }
        }
    }
    if (!tex.id) Log_Error("OBJ: cannot load texture %s", path);
    if (*count < max) { snprintf(paths[*count], PATH_UTIL_MAX, "%s", path); loaded[(*count)++] = tex; }
    return tex;
}

Model ObjModel_Load(const char *path) {
    Model model = { 0 };
    char *text = VirtualFiles_ReadText(path);
    if (!text) { Log_Error("OBJ: cannot read %s", path); return model; }
    char dir[PATH_UTIL_MAX];
    Path_Parent(path, dir, sizeof dir);
    Floats v = { 0 }, vt = { 0 }, vn = { 0 };
    Materials ms = { 0 };
    int cur = -1;
    long face[64][3];
    for (char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        while (*line == ' ' || *line == '\t') line++;
        const char *r;
        if (line[0] == 'v' && (line[1] == ' ' || line[1] == '\t')) {
            float p[3] = { 0, 0, 0 };
            read_floats(line + 2, p, 3);
            push(&v, p, 3);
        } else if (keyword(line, "vt", &r)) {
            float t[2] = { 0, 0 };
            read_floats(r, t, 2);
            t[1] = 1.0f - t[1];                              // OBJ's V runs up
            push(&vt, t, 2);
        } else if (keyword(line, "vn", &r)) {
            float n[3] = { 0, 1, 0 };
            read_floats(r, n, 3);
            push(&vn, n, 3);
        } else if (keyword(line, "mtllib", &r)) {
            char word[PATH_UTIL_MAX], full[PATH_UTIL_MAX * 2];
            rest_of_line(r, word, sizeof word);
            snprintf(full, sizeof full, "%s/%s", dir, word);
            read_mtl(&ms, full);
        } else if (keyword(line, "usemtl", &r)) {
            char word[64];
            rest_of_line(r, word, sizeof word);
            cur = find_material(&ms, word);
        } else if (keyword(line, "f", &r)) {
            int n = 0;
            const char *s = r;
            while (n < 64) {
                while (*s == ' ' || *s == '\t') s++;
                if (*s == '\0' || *s == '\r' || *s == '\n' || *s == '#') break;
                const char *next = corner(s, v.n / 3, vt.n / 2, vn.n / 3, face[n]);
                if (next == s) break;
                if (face[n][0] >= 0) n++;
                s = next;
                while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') s++;
            }
            if (n < 3) continue;
            if (cur < 0) cur = find_material(&ms, "");
            if (cur < 0) break;
            ObjMaterial *m = &ms.m[cur];
            for (int k = 1; k + 1 < n; k++) {               // a fan
                const long *c[3] = { face[0], face[k], face[k + 1] };
                Vector3 p[3];
                for (int j = 0; j < 3; j++) memcpy(&p[j], &v.d[c[j][0] * 3], sizeof p[j]);
                Vector3 flat = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(p[1], p[0]), Vector3Subtract(p[2], p[0])));
                for (int j = 0; j < 3; j++) {
                    float uv[2] = { 0, 0 };
                    if (c[j][1] >= 0) memcpy(uv, &vt.d[c[j][1] * 2], sizeof uv);
                    const float *nrm = c[j][2] >= 0 ? &vn.d[c[j][2] * 3] : &flat.x;
                    push(&m->pos, &p[j].x, 3);
                    push(&m->uv, uv, 2);
                    push(&m->nrm, nrm, 3);
                }
            }
        }
    }
    VirtualFiles_Free(text);

    // Materials: 0 is the default, then one per OBJ material; meshes: one per material used
    enum { MAX_TEX = 64 };
    static char tex_paths[MAX_TEX][PATH_UTIL_MAX];
    Texture2D tex_loaded[MAX_TEX];
    int tex_count = 0, used = 0;
    for (int i = 0; i < ms.count; i++) if (ms.m[i].pos.n) used++;
    if (used) {
        model.materialCount = ms.count + 1;
        model.materials = MemAlloc(sizeof(Material) * (unsigned)model.materialCount);
        model.materials[0] = LoadMaterialDefault();
        model.meshes = MemAlloc(sizeof(Mesh) * (unsigned)used);
        model.meshMaterial = MemAlloc(sizeof(int) * (unsigned)used);
        for (int i = 0; i < ms.count; i++) {
            ObjMaterial *om = &ms.m[i];
            Material *mat = &model.materials[i + 1];
            *mat = LoadMaterialDefault();
            mat->maps[MATERIAL_MAP_DIFFUSE].color = om->color;
            if (om->texture[0] && om->pos.n) {
                Texture2D t = texture_for(om->texture, tex_paths, tex_loaded, &tex_count, MAX_TEX);
                if (t.id) mat->maps[MATERIAL_MAP_DIFFUSE].texture = t;
            }
            if (!om->pos.n) continue;
            Mesh mesh = { 0 };
            mesh.vertexCount = (int)(om->pos.n / 3);
            mesh.triangleCount = mesh.vertexCount / 3;
            mesh.vertices = MemAlloc((unsigned)(om->pos.n * sizeof(float)));
            mesh.texcoords = MemAlloc((unsigned)(om->uv.n * sizeof(float)));
            mesh.normals = MemAlloc((unsigned)(om->nrm.n * sizeof(float)));
            memcpy(mesh.vertices, om->pos.d, om->pos.n * sizeof(float));
            memcpy(mesh.texcoords, om->uv.d, om->uv.n * sizeof(float));
            memcpy(mesh.normals, om->nrm.d, om->nrm.n * sizeof(float));
            UploadMesh(&mesh, false);
            model.meshMaterial[model.meshCount] = i + 1;
            model.meshes[model.meshCount++] = mesh;
        }
        model.transform = MatrixIdentity();
    }
    // Materials naming the same image share one texture. UnloadModel then deletes that GL
    // texture once per material, back to back: deleting a deleted name is a no-op in GL.
    for (int i = 0; i < ms.count; i++) { free(ms.m[i].pos.d); free(ms.m[i].uv.d); free(ms.m[i].nrm.d); }
    free(ms.m);
    free(v.d); free(vt.d); free(vn.d);
    if (!used) Log_Error("OBJ: %s has no faces", path);
    return model;
}

int ObjModel_MaterialNames(const char *path, char (*out)[64], int max) {
    char *text = VirtualFiles_ReadText(path);
    if (!text) return 0;
    char dir[PATH_UTIL_MAX];
    Path_Parent(path, dir, sizeof dir);
    Materials ms = { 0 };
    for (char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        while (*line == ' ' || *line == '\t') line++;
        const char *r;
        char word[PATH_UTIL_MAX], full[PATH_UTIL_MAX * 2];
        if (keyword(line, "mtllib", &r)) {
            rest_of_line(r, word, sizeof word);
            snprintf(full, sizeof full, "%s/%s", dir, word);
            if (VirtualFiles_Exists(full)) read_mtl(&ms, full);
        } else if (keyword(line, "usemtl", &r)) {
            rest_of_line(r, word, 64);
            find_material(&ms, word);
        } else if (keyword(line, "f", &r) && ms.count == 0) find_material(&ms, "");
    }
    VirtualFiles_Free(text);
    int n = ms.count + 1;
    if (max > 0) out[0][0] = '\0';
    for (int i = 0; i < ms.count && i + 1 < max; i++) memcpy(out[i + 1], ms.m[i].name, 64);
    free(ms.m);
    return n;
}
