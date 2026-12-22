// Tests for editor actions (editor/actions.c): running by name, shortcuts, macros and the
// shortcuts file.
#include "test.h"
#include "app/actions.h"
#include <raylib.h>
#include <string.h>

static int saves, undos, redos;
static bool can_save = true;
static char log_text[64];

static void save(void) { saves++; strcat(log_text, "s"); }
static void undo(void) { undos++; strcat(log_text, "u"); }
static void redo(void) { redos++; }
static bool save_ok(void) { return can_save; }

static int begins, ends;
static void mbegin(const char *label) { (void)label; begins++; strcat(log_text, "["); }
static void mend(void) { ends++; strcat(log_text, "]"); }

static void reset(void) {
    Actions_Clear();
    saves = undos = redos = begins = ends = 0;
    can_save = true;
    log_text[0] = '\0';
    Actions_SetMacroHooks(mbegin, mend);
    Actions_SetFocus(NULL);
    Action a[] = {
        { "file.save", "Save", save, save_ok, { { KEY_S, ACTION_CTRL }, { 0, 0 } }, NULL },
        { "edit.undo", "Undo", undo, NULL, { { KEY_Z, ACTION_CTRL }, { 0, 0 } }, NULL },
        { "edit.redo", "Redo", redo, NULL, { { KEY_Z, ACTION_CTRL | ACTION_SHIFT }, { KEY_Y, ACTION_CTRL } }, NULL },
    };
    for (int i = 0; i < 3; i++) Actions_Register(&a[i]);
}

TEST(register_and_run) {
    reset();
    CHECK_EQ_INT(Actions_Count(), 3);
    Action dup = { "file.save", "Again", save, NULL, { { 0, 0 }, { 0, 0 } }, NULL };
    CHECK(!Actions_Register(&dup));
    CHECK(strcmp(Actions_Label("edit.undo"), "Undo") == 0);
    CHECK(Actions_Run("file.save"));
    can_save = false;
    CHECK(!Actions_Enabled("file.save"));
    CHECK(!Actions_Run("file.save"));
    CHECK(!Actions_Run("no.such"));
    CHECK_EQ_INT(saves, 1);
}

TEST(shortcuts_run_their_action) {
    reset();
    CHECK(Actions_Press(KEY_Z, ACTION_CTRL));
    CHECK(Actions_Press(KEY_Z, ACTION_CTRL | ACTION_SHIFT));
    CHECK(Actions_Press(KEY_Y, ACTION_CTRL));
    CHECK(!Actions_Press(KEY_Z, 0));                   // modifiers must match exactly
    CHECK_EQ_INT(undos, 1);
    CHECK_EQ_INT(redos, 2);
}

static int pressed_key;
static bool pressed(int key) { return key == pressed_key; }

TEST(poll_runs_pressed_shortcut) {
    reset();
    pressed_key = KEY_S;
    CHECK_EQ_INT(Actions_Poll(pressed, ACTION_CTRL), 1);
    CHECK_EQ_INT(Actions_Poll(pressed, 0), 0);
    CHECK_EQ_INT(saves, 1);
}

TEST(binding_takes_the_key_from_another_action) {
    reset();
    Actions_Bind("file.save", 1, (Shortcut){ KEY_Y, ACTION_CTRL });
    CHECK(strcmp(Actions_ForShortcut((Shortcut){ KEY_Y, ACTION_CTRL }), "file.save") == 0);
    CHECK_EQ_INT(Actions_Key("edit.redo", 1).key, 0);
    Actions_Bind("file.save", 0, (Shortcut){ 0, 0 });
    CHECK(!Actions_Press(KEY_S, ACTION_CTRL));
}

TEST(shortcut_text_round_trips) {
    Shortcut s;
    char text[32];
    const char *cases[] = { "Ctrl+Shift+Z", "F5", "Del", "Alt+[", "Ctrl+Alt+PageDown", "Shift+7" };
    for (int i = 0; i < 6; i++) {
        CHECK(Shortcut_Parse(cases[i], &s));
        Shortcut_Format(s, text, sizeof text);
        CHECK(strcmp(text, cases[i]) == 0);
    }
    CHECK(Shortcut_Parse(" ctrl + d ", &s) && s.key == KEY_D && s.mods == ACTION_CTRL);
    CHECK(Shortcut_Parse("Delete", &s) && s.key == KEY_DELETE);
    CHECK(!Shortcut_Parse("Ctrl+", &s));
    CHECK(!Shortcut_Parse("Hyper+A", &s));
    CHECK(!Shortcut_Parse("NoSuchKey", &s));
    reset();
    CHECK(strcmp(Actions_KeyText("edit.redo"), "Ctrl+Shift+Z") == 0);
}

TEST(macro_runs_steps_as_one_group) {
    reset();
    CHECK(Actions_DefineMacro("macro.both", "Both", "edit.undo, file.save ,no.such"));
    CHECK(!Actions_DefineMacro("edit.undo", "x", "file.save"));    // not a macro id
    CHECK(Actions_Run("macro.both"));
    CHECK(strcmp(log_text, "[us]") == 0);
    CHECK(Actions_DefineMacro("macro.outer", NULL, "macro.both, edit.undo"));
    CHECK(strcmp(Actions_Label("macro.outer"), "outer") == 0);
    log_text[0] = '\0';
    CHECK(Actions_Run("macro.outer"));
    CHECK(strcmp(log_text, "[[us]u]") == 0);
    CHECK(Actions_DefineMacro("macro.loop", NULL, "macro.loop"));  // runs itself: stops
    CHECK(Actions_Run("macro.loop"));
    CHECK_EQ_INT(begins, ends);
}

TEST(config_round_trip) {
    reset();
    Config c;
    Config_Clear(&c);
    Config_Set(&c, "edit.undo", "Ctrl+U");
    Config_Set(&c, "edit.redo", "none");
    Config_Set(&c, "macro.twice", "file.save, file.save | Ctrl+Alt+S");
    Config_Set(&c, "unknown.thing", "Ctrl+K");
    Actions_LoadConfig(&c);
    CHECK(Actions_Press(KEY_U, ACTION_CTRL));
    CHECK(!Actions_Press(KEY_Z, ACTION_CTRL));
    CHECK(!Actions_Press(KEY_Y, ACTION_CTRL));
    CHECK(Actions_Press(KEY_S, ACTION_CTRL | ACTION_ALT));
    CHECK_EQ_INT(saves, 2);

    Config out;
    Config_Clear(&out);
    Actions_SaveConfig(&out);
    CHECK(strcmp(Config_Get(&out, "edit.undo", ""), "Ctrl+U") == 0);
    CHECK(strcmp(Config_Get(&out, "edit.redo", ""), "none") == 0);
    CHECK(strcmp(Config_Get(&out, "file.save", ""), "Ctrl+S") == 0);
    CHECK(strcmp(Config_Get(&out, "macro.twice", ""), "file.save, file.save | Ctrl+Alt+S") == 0);

    reset();                                           // and back in
    Actions_LoadConfig(&out);
    CHECK(Actions_Press(KEY_U, ACTION_CTRL));
    CHECK(Actions_Run("macro.twice"));
    CHECK_EQ_INT(saves, 2);
}

// ---------- Scopes ----------

static int scene_renames, file_renames, global_f2;
static bool file_ok = true;
static void scene_rename(void) { scene_renames++; }
static void file_rename(void) { file_renames++; }
static void f2(void) { global_f2++; }
static bool file_can(void) { return file_ok; }

static void reset_scoped(void) {
    reset();
    scene_renames = file_renames = global_f2 = 0;
    file_ok = true;
    Action a[] = {
        { "scene.rename", "Rename", scene_rename, NULL, { { KEY_F2, 0 }, { 0, 0 } }, "scene" },
        { "files.rename", "Rename", file_rename, file_can, { { KEY_F2, 0 }, { 0, 0 } }, "files" },
    };
    for (int i = 0; i < 2; i++) CHECK(Actions_Register(&a[i]));
}

TEST(scoped_keys_need_their_focus) {
    reset_scoped();
    CHECK(strcmp(Actions_Scope("files.rename"), "files") == 0);
    CHECK(strcmp(Actions_Scope("file.save"), "") == 0);
    CHECK(!Actions_Scope("no.such"));
    // both kept F2: different scopes
    CHECK_EQ_INT(Actions_Key("scene.rename", 0).key, KEY_F2);
    CHECK_EQ_INT(Actions_Key("files.rename", 0).key, KEY_F2);
    CHECK(!Actions_Press(KEY_F2, 0));                  // no focus
    CHECK(!Actions_ForShortcut((Shortcut){ KEY_F2, 0 }));
    Actions_SetFocus("scene");
    CHECK(strcmp(Actions_ForShortcut((Shortcut){ KEY_F2, 0 }), "scene.rename") == 0);
    CHECK(Actions_Press(KEY_F2, 0));
    Actions_SetFocus("files");
    pressed_key = KEY_F2;
    CHECK_EQ_INT(Actions_Poll(pressed, 0), 1);
    CHECK_EQ_INT(scene_renames, 1);
    CHECK_EQ_INT(file_renames, 1);
    CHECK(Actions_Press(KEY_S, ACTION_CTRL));          // global keys still work with a focus
    CHECK_EQ_INT(saves, 1);
}

TEST(scoped_key_wins_over_global) {
    reset_scoped();
    Action g = { "app.help", "Help", f2, NULL, { { KEY_F2, 0 }, { 0, 0 } }, NULL };
    CHECK(Actions_Register(&g));
    CHECK_EQ_INT(Actions_Key("files.rename", 0).key, KEY_F2);   // a global does not take it
    pressed_key = KEY_F2;
    CHECK_EQ_INT(Actions_Poll(pressed, 0), 1);         // no focus: the global
    CHECK_EQ_INT(global_f2, 1);
    Actions_SetFocus("files");
    CHECK_EQ_INT(Actions_Poll(pressed, 0), 1);         // the scoped one, only
    CHECK_EQ_INT(file_renames, 1);
    CHECK_EQ_INT(global_f2, 1);
    file_ok = false;                                   // cannot run: the global does
    CHECK_EQ_INT(Actions_Poll(pressed, 0), 1);
    CHECK_EQ_INT(global_f2, 2);
    CHECK_EQ_INT(file_renames, 1);
}

TEST(binding_takes_the_key_only_within_a_scope) {
    reset_scoped();
    Actions_Bind("scene.rename", 0, (Shortcut){ KEY_R, 0 });
    CHECK_EQ_INT(Actions_Key("files.rename", 0).key, KEY_F2);
    Action other = { "scene.focus", "Focus", f2, NULL, { { KEY_R, 0 }, { 0, 0 } }, "scene" };
    CHECK(Actions_Register(&other));                   // same scope: takes R
    CHECK_EQ_INT(Actions_Key("scene.rename", 0).key, 0);
    // rebinding through the shortcuts file
    Config c;
    Config_Clear(&c);
    Config_Set(&c, "files.rename", "Ctrl+R, F2");
    Actions_LoadConfig(&c);
    Actions_SetFocus("files");
    CHECK(Actions_Press(KEY_R, ACTION_CTRL));
    CHECK(Actions_Press(KEY_F2, 0));
    CHECK_EQ_INT(file_renames, 2);
    Config out;
    Config_Clear(&out);
    Actions_SaveConfig(&out);
    CHECK(strcmp(Config_Get(&out, "files.rename", ""), "Ctrl+R, F2") == 0);
}

int main(void) {
    RUN(register_and_run);
    RUN(shortcuts_run_their_action);
    RUN(poll_runs_pressed_shortcut);
    RUN(binding_takes_the_key_from_another_action);
    RUN(shortcut_text_round_trips);
    RUN(macro_runs_steps_as_one_group);
    RUN(config_round_trip);
    RUN(scoped_keys_need_their_focus);
    RUN(scoped_key_wins_over_global);
    RUN(binding_takes_the_key_only_within_a_scope);
    return TEST_RESULT();
}
