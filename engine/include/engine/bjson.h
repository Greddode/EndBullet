#ifndef ENGINE_BJSON_H
#define ENGINE_BJSON_H
#include <stdbool.h>
#include <stddef.h>

// A compact binary form of any JSON document (a cJSON tree), for shipped games: the editor
// keeps JSON text (readable, diffable), the exporter writes this. The engine's JSON loaders
// (project, scene, terrain, VirtualFiles_LoadJSON) take either form and tell them apart by the magic.
//
// FORMAT (version 1, numbers little-endian, "varint" = unsigned LEB128, at most 10 bytes):
//
//   header, 16 bytes: "EBJS", u8 version (1), u8 0, u16 0, u32 body size, u32 body CRC-32
//   body:
//     varint key count, then each key: varint length, UTF-8 bytes
//         (every object member name, once: members refer to it by index)
//     the root value
//   a value is a tag byte, then:
//     0 null, 1 false, 2 true
//     3 integer     zig-zag varint (whole numbers up to 2^53 in size)
//     4 float32     4 bytes (numbers a float holds exactly)
//     5 float64     8 bytes (any other number)
//     6 string      varint length, UTF-8 bytes
//     7 array       varint count, the values
//     8 object      varint count, then per member: varint key index, the value
//     9 raw JSON    varint length, bytes (cJSON_Raw)
//
// Numbers come back exactly as they were (a double's bits). Decoding checks the header, the
// CRC, every length and count against what is left, nesting depth, and that nothing trails
// the root value, so damaged input gives NULL, never a crash or a partial tree.

#define BINARY_JSON_MAGIC    "EBJS"
#define BINARY_JSON_VERSION  1
#define BINARY_JSON_HEADER   16

struct cJSON;

bool          BinaryJson_Is(const void *data, size_t size);       // starts with the magic
// malloc'd bytes (free with BinaryJson_Free), NULL if the tree cannot be encoded.
void         *BinaryJson_Encode(const struct cJSON *json, size_t *out_size);
struct cJSON *BinaryJson_Decode(const void *data, size_t size);  // NULL if damaged
void          BinaryJson_Free(void *data);
// Either form: binary when it starts with the magic, else JSON text (a UTF-8 mark is
// skipped). NULL if neither.
struct cJSON *BinaryJson_Parse(const void *data, size_t size);

#endif
