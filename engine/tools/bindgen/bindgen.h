#ifndef BINDGEN_H
#define BINDGEN_H
// Shared by bindgen.c (the headers and the Lua glue) and manifest.c (the script API's description).
#include <stdbool.h>
#include <stddef.h>

extern const char *current_file;                 // what fail() names

void  fail(int line, const char *fmt, ...);      // prints "file:line: error: ..." and ends the program
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *read_file(const char *path);               // NULL if it cannot be read
void  write_file(const char *path, const char *text, size_t size);

// A growing text buffer for the output.
typedef struct { char *s; size_t len, cap; } Text;
void out(Text *t, const char *fmt, ...);

// ---------- The manifest ----------

// Types are kept as text, in the language of the .api files (engine/api/README.md)
typedef struct { char *name, *type, *doc; bool optional, variadic; } ApiField;   // a parameter or a field
typedef struct {
    char     *name, *doc;
    ApiField *params;
    int       param_count;
    char    **returns;
    int       return_count;
    bool      native;                            // an EB_SCRIPT function
} ApiFunction;

void Manifest_Read(const char *path, const char *text);                 // a .api file
void Manifest_AddFunction(const char *module, const ApiFunction *fn);   // an EB_SCRIPT function; takes its strings
void Manifest_AddEnum(const char *name, char *const *values, int count);
void Manifest_Check(void);                       // every type named exists, nothing is there twice
void Manifest_WriteJSON(Text *o);
void Manifest_WriteHeader(Text *o);             // what a language library needs of it, as C tables
void Manifest_WriteTypes(Text *o);              // endbullet.d.ts, for editors
void Manifest_WritePythonTypes(Text *o);        // endbullet.pyi
void Manifest_WriteCpp(Text *header, Text *source);      // endbullet_api.hpp and .cpp (manifest_cpp.c)
void Manifest_WriteRust(Text *out);                      // endbullet_api.rs (manifest_rust.c)

#endif
