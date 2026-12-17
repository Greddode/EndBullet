#include "app/console.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

static char lines[CONSOLE_HISTORY][CONSOLE_LINE];
static int  count;          // lines kept, the newest at count - 1
static int  walk;           // where Recall is: count means "the line being typed"

// The line goes in a long string [==[ ... ]==] with enough '=' that it cannot end early.
// It is tried as "return <line>" first, so an expression prints its values.
bool Console_Wrap(const char *line, char *out, size_t size) {
    char close[16] = "]";
    int level = 0;
    for (;;) {
        snprintf(close, sizeof close, "]%.*s]", level, "==========");
        if (!strstr(line, close)) break;
        if (++level > 10) return false;
    }
    int n = snprintf(out, size,
        "local src = [%.*s[%s]%.*s]\n"
        "local f, err = load('return ' .. src, '=console')\n"
        "if not f then f, err = load(src, '=console') end\n"
        "if not f then error(err, 0) end\n"
        "local r = table.pack(f())\n"
        "if r.n > 0 then\n"
        "  local t = {}\n"
        "  for i = 1, r.n do t[i] = tostring(r[i]) end\n"
        "  print(table.concat(t, '\\t'))\n"
        "end\n",
        level, "==========", line, level, "==========");
    return n > 0 && (size_t)n < size;
}

static void keep(const char *line) {
    if (count && strcmp(lines[count - 1], line) == 0) return;
    if (count == CONSOLE_HISTORY) { memmove(lines[0], lines[1], sizeof lines[0] * (CONSOLE_HISTORY - 1)); count--; }
    snprintf(lines[count++], CONSOLE_LINE, "%s", line);
}

bool Console_Run(ScriptVM *vm, const char *line) {
    while (*line == ' ' || *line == '\t') line++;
    walk = count;
    if (!*line) return false;
    keep(line);
    walk = count;
    Log_Info("> %s", line);
    if (!vm) { Log_Warning("The console runs Lua in the playing game: press Play first"); return false; }
    char chunk[CONSOLE_LINE + 512];
    if (!Console_Wrap(line, chunk, sizeof chunk)) { Log_Error("Console: the line is too long"); return false; }
    return ScriptVM_RunString(vm, chunk, "console");
}

int Console_HistoryCount(void) { return count; }

const char *Console_Recall(int dir) {
    walk += dir < 0 ? -1 : 1;
    if (walk < 0) walk = 0;
    if (walk >= count) { walk = count; return ""; }
    return lines[walk];
}

void Console_ClearHistory(void) { count = walk = 0; }
