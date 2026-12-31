// Tests for the command palette's search (editor/app/palette.c).
#include "test.h"
#include "app/palette.h"
#include "app/actions.h"
#include <string.h>

static void nothing(void) {}
static bool never(void) { return false; }

int main(void) {
    test_current = "palette";
    CHECK(Palette_Score("", "Save") == 0);
    CHECK(Palette_Score("xyz", "Save") < 0);
    CHECK(Palette_Score("sv", "Save") >= 0);
    CHECK(Palette_Score("vs", "Save") < 0);
    CHECK(Palette_Score("SAVE", "save") >= 0);
    CHECK(Palette_Score("save", "Save") > Palette_Score("save", "Show all variables"));
    CHECK(Palette_Score("de", "Delete entity") > Palette_Score("de", "Redo edit"));
    CHECK(Palette_Score("dup en", "Duplicate entity") >= 0);

    Actions_Clear();
    Action a[] = {
        { "file.save", "Save", nothing, NULL, { { 0, 0 }, { 0, 0 } }, NULL },
        { "file.save_as", "Save as...", nothing, NULL, { { 0, 0 }, { 0, 0 } }, NULL },
        { "scene.duplicate", "Duplicate entity", nothing, NULL, { { 0, 0 }, { 0, 0 } }, NULL },
        { "scene.delete", "Delete entity", nothing, never, { { 0, 0 }, { 0, 0 } }, NULL },
        { "help.about", "About", nothing, NULL, { { 0, 0 }, { 0, 0 } }, NULL },
    };
    for (size_t i = 0; i < sizeof a / sizeof *a; i++) Actions_Register(&a[i]);
    const char *ids[8];
    int n = Palette_Search("", ids, 8);
    CHECK(n == 4);
    CHECK(strcmp(ids[0], "file.save") == 0);
    n = Palette_Search("save", ids, 8);
    CHECK(n == 2 && strcmp(ids[0], "file.save") == 0 && strcmp(ids[1], "file.save_as") == 0);
    n = Palette_Search("entity", ids, 8);
    CHECK(n == 1 && strcmp(ids[0], "scene.duplicate") == 0);
    n = Palette_Search("a", ids, 2);
    CHECK(n == 2);
    n = Palette_Search("zzz", ids, 8);
    CHECK(n == 0);
    return TEST_RESULT();
}
