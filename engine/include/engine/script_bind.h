#ifndef ENGINE_SCRIPT_BIND_H
#define ENGINE_SCRIPT_BIND_H

// EB_SCRIPT: marks an engine function for Lua.
//
// Put it in front of a declaration in a public header (engine/include/engine/*.h):
//
//     EB_SCRIPT float Terrain_HeightAt(const Terrain *t, float x, float z);
//
// At build time tools/bindgen reads the headers and writes the Lua glue for every marked
// function (build/engine/generated/script_bindings.c). In Lua the function lives in a table
// named by the part before the first underscore, under the rest of the name:
//
//     local h = Terrain.HeightAt(x, z)
//
// The function, with the comment beside or just above its declaration, also goes into the
// description of the script API (api.json; engine/api/README.md).
//
// To C the macro is empty. The generator understands only declarations it can turn into
// Lua calls, and stops the build with file:line if a marked one uses anything else:
//
//   parameters and results   bool, int, int32_t, uint32_t, unsigned, uint16_t, uint8_t,
//                            float, double, const char *, an enum declared in a scanned
//                            header (passed as an integer; its values are exported as a
//                            table of the enum's name), Entity (an integer, nil for none),
//                            Vector2, Vector3, Vector4, Quaternion ({x, y, z, w} tables),
//                            Color ({r, g, b, a}), Ray ({position = v, direction = v})
//   result only              void
//   taken from the script VM World *, const World * (the VM's world), Terrain *,
//                            const Terrain * (ScriptVM_SetTerrain): not passed from Lua
//   outputs                  a non-const pointer to a value type above (Vector3 *hit,
//                            float *dx ...): not passed; returned after the result
//
//     EB_SCRIPT bool Terrain_Raycast(const Terrain *t, Ray ray, float max_dist, Vector3 *hit);
//     -- Lua: local found, hit = Terrain.Raycast({position = p, direction = d}, 100)
//
// A declaration must be one statement ending in ';' (it may span lines). No variadic
// functions, arrays or function pointers: write a small wrapper with plain types instead.
#define EB_SCRIPT

#endif
