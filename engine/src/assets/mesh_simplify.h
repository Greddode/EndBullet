#ifndef ENGINE_MESH_SIMPLIFY_H
#define ENGINE_MESH_SIMPLIFY_H
// Fewer triangles for the same shape: a simpler copy of a mesh, for drawing it from far away (LODs made on import, scene_render.h
// "Simplified copies"). Edge collapses ordered by the error they add (quadric error metrics), each one moving a vertex onto its
// neighbour, so no vertex is invented: what is left keeps its own normal, texture coordinates, tangent and colour.
//
// What it keeps:
//  - the border. A vertex on an open edge is never moved, so the outline of a mesh stays. A texture seam or a hard edge (the file gave each
//    spot a vertex for each way it looks) does not stop it, but a vertex on a seam only moves along the seam, and a vertex that is moved
//    takes the look (normal, texture position) of the nearest vertex at its new spot;
//  - the shape. An edge is only collapsed when it turns no triangle over and leaves the mesh a surface (no pinched corners);
//  - pieces of different materials stay separate (one call simplifies one mesh, which has one material).
// A mesh made of nothing but borders (every triangle on its own) can't be made simpler and is refused.
//
// Works on CPU arrays only (no GPU calls), so it is safe on a job thread. Private to the engine.
#include <raylib.h>
#include <stdbool.h>

// 'src' must have 16-bit indices. 'ratio' is the share of triangles wanted (0.25 = a quarter). On success *out is a new mesh
// (CPU arrays only, not uploaded; the caller owns it) with at least one triangle, and true comes back; false when nothing useful
// came of it (no indices, too few triangles, or fewer than a tenth of the triangles could go).
bool MeshSimplify(const Mesh *src, float ratio, Mesh *out);

// A copy of a mesh with nothing changed (CPU arrays only)
Mesh MeshSimplify_Copy(const Mesh *src);

// Triangles in a mesh, indexed or not
static inline int MeshSimplify_Triangles(const Mesh *m) { return m->indices ? m->triangleCount : m->vertexCount / 3; }

#endif
