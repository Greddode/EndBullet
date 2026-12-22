// The node types of visual scripts and animation graphs (graph.h), written as a table that
// is read into GraphNodeDefs: one line per type with its pins, its properties and, for
// scripts, the Lua it becomes (graph_internal.h).
#include "engine/graph.h"
#include "engine/script.h"
#include "scripting/graph_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *type, *title, *category;
    const char *in, *out;          // pins: ">" flow in, "name:k=fallback" data, ">name" flow out
    const char *props;             // "key=default key=default"
    const char *emit;              // Lua template
} NodeSrc;

// clang-format off
static const NodeSrc script_nodes[] = {
    // Events: where the flow starts
    { "event.start",  "Start",  "Events", "", ">then", "", "#event" },
    { "event.update", "Update", "Events", "", ">then dt:n", "", "#event" },
    { "event.stop",   "Stop",   "Events", "", ">then", "", "#event" },
    { "event.method", "Method (on_pressed, on_collision ...)", "Events", "", ">then other:e", "name=on_pressed", "#event" },
    { "event.animation",     "Animation event", "Events", "", ">then name:s", "", "#event" },
    { "event.animation_end", "Animation ended", "Events", "", ">then name:s", "", "#event" },
    // Flow
    { "flow.branch",   "Branch",   "Flow", "> cond:b", ">true >false", "", "#branch" },
    { "flow.sequence", "Sequence", "Flow", ">", ">then0 >then1 >then2", "", "#sequence" },
    { "flow.for",      "For",      "Flow", "> first:n=1 last:n=10", ">body >done index:n", "", "#for" },
    { "flow.while",    "While",    "Flow", "> cond:b", ">body >done", "", "#while" },
    { "flow.each",     "For each entity with", "Flow", ">", ">body >done entity:e component:a", "component=Transform", "#each" },
    { "flow.wait",     "Wait",     "Flow", "> seconds:n=1", ">then", "", "#wait" },
    // Variables
    { "var.get", "Get variable", "Variables", "", "value:a", "name=value", "(self.v.$name)" },
    { "var.set", "Set variable", "Variables", "> value:a", ">then", "name=value", "!self.v.$name = %value" },
    // Values
    { "const.number", "Number", "Values", "", "value:n", "value=0", "$#value" },
    { "const.string", "Text",   "Values", "", "value:s", "value=", "$$value" },
    { "const.bool",   "Boolean (true or false)", "Values", "", "value:b", "value=true", "$value" },
    { "const.key",    "Key (W, SPACE ...)", "Values", "", "key:n", "name=SPACE", "(Key.$name)" },
    { "time.clock",   "Time (seconds)", "Values", "", "seconds:n", "", "os.clock()" },
    // Maths
    { "math.add", "Add",      "Math", "a:n b:n", "r:n", "", "(%a + %b)" },
    { "math.sub", "Subtract", "Math", "a:n b:n", "r:n", "", "(%a - %b)" },
    { "math.mul", "Multiply", "Math", "a:n=1 b:n=1", "r:n", "", "(%a * %b)" },
    { "math.div", "Divide",   "Math", "a:n b:n=1", "r:n", "", "(%a / %b)" },
    { "math.mod", "Remainder", "Math", "a:n b:n=1", "r:n", "", "(%a % %b)" },
    { "math.pow", "Power",    "Math", "a:n b:n=2", "r:n", "", "(%a ^ %b)" },
    { "math.min", "Min",      "Math", "a:n b:n", "r:n", "", "math.min(%a, %b)" },
    { "math.max", "Max",      "Math", "a:n b:n", "r:n", "", "math.max(%a, %b)" },
    { "math.abs", "Abs",      "Math", "a:n", "r:n", "", "math.abs(%a)" },
    { "math.floor", "Floor",  "Math", "a:n", "r:n", "", "math.floor(%a)" },
    { "math.ceil", "Ceil",    "Math", "a:n", "r:n", "", "math.ceil(%a)" },
    { "math.sqrt", "Square root", "Math", "a:n", "r:n", "", "math.sqrt(%a)" },
    { "math.sin", "Sin",      "Math", "a:n", "r:n", "", "math.sin(%a)" },
    { "math.cos", "Cos",      "Math", "a:n", "r:n", "", "math.cos(%a)" },
    { "math.lerp", "Lerp",    "Math", "a:n b:n=1 t:n=0.5", "r:n", "", "((%a) + ((%b) - (%a)) * (%t))" },
    { "math.clamp", "Clamp",  "Math", "v:n lo:n=0 hi:n=1", "r:n", "", "math.max(%lo, math.min(%hi, %v))" },
    { "math.random", "Random number", "Math", "> lo:n=0 hi:n=1", ">then r:n", "", "!@r = (%lo) + math.random() * ((%hi) - (%lo))" },
    // Logic
    { "cmp.eq", "Equal",         "Logic", "a:a b:a", "r:b", "", "(%a == %b)" },
    { "cmp.ne", "Not equal",     "Logic", "a:a b:a", "r:b", "", "(%a ~= %b)" },
    { "cmp.lt", "Less than",     "Logic", "a:n b:n", "r:b", "", "(%a < %b)" },
    { "cmp.le", "Less or equal", "Logic", "a:n b:n", "r:b", "", "(%a <= %b)" },
    { "cmp.gt", "Greater than",  "Logic", "a:n b:n", "r:b", "", "(%a > %b)" },
    { "cmp.ge", "Greater or equal", "Logic", "a:n b:n", "r:b", "", "(%a >= %b)" },
    { "logic.and", "And", "Logic", "a:b b:b", "r:b", "", "(%a and %b)" },
    { "logic.or",  "Or",  "Logic", "a:b b:b", "r:b", "", "(%a or %b)" },
    { "logic.not", "Not", "Logic", "a:b", "r:b", "", "(not %a)" },
    { "text.join", "Join text", "Logic", "a:a=\"\" b:a=\"\"", "r:s", "", "(tostring(%a) .. tostring(%b))" },
    // Vectors
    { "vec3.make",   "Make vector",  "Vector", "x:n y:n z:n", "v:3", "", "vector3(%x, %y, %z)" },
    { "vec3.split",  "Split vector", "Vector", "v:3", "x:n y:n z:n", "", "(%v).x|(%v).y|(%v).z" },
    { "vec3.add",    "Add vectors",  "Vector", "a:3 b:3", "r:3", "", "vector3((%a).x + (%b).x, (%a).y + (%b).y, (%a).z + (%b).z)" },
    { "vec3.sub",    "Subtract vectors", "Vector", "a:3 b:3", "r:3", "", "vector3((%a).x - (%b).x, (%a).y - (%b).y, (%a).z - (%b).z)" },
    { "vec3.scale",  "Scale vector", "Vector", "v:3 s:n=1", "r:3", "", "vector3((%v).x * (%s), (%v).y * (%s), (%v).z * (%s))" },
    { "vec3.length", "Vector length", "Vector", "v:3", "r:n", "", "math.sqrt((%v).x * (%v).x + (%v).y * (%v).y + (%v).z * (%v).z)" },
    { "vec2.make",   "Make 2D vector",  "Vector", "x:n y:n", "v:a", "", "vector2(%x, %y)" },
    { "vec2.split",  "Split 2D vector", "Vector", "v:a=vector2(0,0)", "x:n y:n", "", "(%v).x|(%v).y" },
    // Entities and components
    { "ecs.self",    "This entity", "Entity", "", "entity:e", "", "self.entity" },
    { "ecs.get",     "Get field",   "Entity", "entity:e=self.entity", "value:a", "component=Transform field=position.y", "(self.world:get(%entity, $$component).$field)" },
    { "ecs.set",     "Set field",   "Entity", "> entity:e=self.entity value:a", ">then", "component=Transform field=position.y", "!self.world:get(%entity, $$component).$field = %value" },
    { "ecs.has",     "Has component", "Entity", "entity:e=self.entity", "r:b", "component=Transform", "self.world:has(%entity, $$component)" },
    { "ecs.add",     "Add component", "Entity", "> entity:e=self.entity", ">then", "component=Transform", "!self.world:add(%entity, $$component)" },
    { "ecs.remove",  "Remove component", "Entity", "> entity:e=self.entity", ">then", "component=Transform", "!self.world:remove(%entity, $$component)" },
    { "ecs.spawn",   "Create entity", "Entity", "> name:s=\"Entity\"", ">then entity:e", "", "!@entity = self.world:spawn(%name)" },
    { "ecs.destroy", "Destroy entity", "Entity", "> entity:e=self.entity", ">then", "", "!self.world:destroy(%entity)" },
    { "ecs.position", "Get position", "Entity", "entity:e=self.entity", "v:3", "", "self.world:position(%entity)" },
    { "ecs.set_position", "Set position", "Entity", "> entity:e=self.entity v:3", ">then", "", "!self.world:set_position(%entity, %v)" },
    // Other
    { "log.print",   "Print", "Other", "> text:a=\"\"", ">then", "", "!print(%text)" },
    { "call.global", "Call Lua function", "Other", "> a:a b:a c:a d:a", ">then result:a", "fn=Events.emit", "#call" },
};

static const NodeSrc anim_nodes[] = {
    { "anim.entry", "Entry",     "States", "", "out:t", "", "" },
    { "anim.any",   "Any state", "States", "", "out:t", "", "" },
    { "anim.state", "State",     "States", "in:t", "out:t", "name= clip= speed=1 loop=true", "" },
    { "anim.blend", "Blend (two clips by a parameter)", "States", "in:t", "out:t",
      "name= clip_a= clip_b= param= min=0 max=1 speed=1 loop=true", "" },
};
// clang-format on

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const NodeSrc *find_src(GraphKind kind, const char *type) {
    const NodeSrc *list = kind == GRAPH_ANIM ? anim_nodes : script_nodes;
    int n = kind == GRAPH_ANIM ? COUNT(anim_nodes) : COUNT(script_nodes);
    for (int i = 0; i < n; i++) if (strcmp(list[i].type, type) == 0) return &list[i];
    return NULL;
}

const char *GraphNode_Template(const char *type) {
    const NodeSrc *s = find_src(GRAPH_SCRIPT, type);
    return s ? s->emit : NULL;
}

const char *GraphNode_FunctionName(const char *type) { return strncmp(type, "fn:", 3) == 0 ? type + 3 : NULL; }

const ScriptFunction *GraphNode_FindFunction(const char *name) {
    const char *dot = strchr(name, '.');
    if (!dot) return NULL;
    for (int i = 0; i < Script_FunctionCount(); i++) {
        const ScriptFunction *f = Script_FunctionAt(i);
        if (strncmp(f->module, name, (size_t)(dot - name)) == 0 && f->module[dot - name] == 0 && strcmp(f->name, dot + 1) == 0) return f;
    }
    return NULL;
}

// ---------- Reading the table ----------

static const char *default_for(char kind) {
    switch (kind) {
    case 'n': return "0";
    case 'b': return "false";
    case 's': return "\"\"";
    case '3': return "vector3(0, 0, 0)";
    default: return "nil";
    }
}

static void add_pin(GraphNodeDef *d, const char *name, char kind, bool output, const char *fallback) {
    if (d->pin_count >= GRAPH_MAX_PINS) return;
    GraphPin *p = &d->pins[d->pin_count++];
    snprintf(p->name, sizeof p->name, "%s", name);
    p->kind = kind;
    p->output = output;
    snprintf(p->fallback, sizeof p->fallback, "%s", fallback && fallback[0] ? fallback : default_for(kind));
}

// Pins from "a:n=1 b:n" (inputs) or ">then r:n" (outputs)
static void read_pins(GraphNodeDef *d, const char *spec, bool output) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", spec);
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        if (tok[0] == '>') { add_pin(d, tok[1] ? tok + 1 : (output ? "then" : "in"), '>', output, ""); continue; }
        char *colon = strchr(tok, ':');
        if (!colon) continue;
        *colon = 0;
        char kind = colon[1];
        const char *eq = strchr(colon + 2, '=');
        if (eq) colon[2 + (eq - (colon + 2))] = 0;
        add_pin(d, tok, kind, output, eq ? eq + 1 : "");
    }
}

static void from_src(const NodeSrc *s, GraphNodeDef *d) {
    memset(d, 0, sizeof *d);
    snprintf(d->type, sizeof d->type, "%s", s->type);
    snprintf(d->title, sizeof d->title, "%s", s->title);
    snprintf(d->category, sizeof d->category, "%s", s->category);
    read_pins(d, s->in, false);
    read_pins(d, s->out, true);
    char buf[200];
    snprintf(buf, sizeof buf, "%s", s->props);
    for (char *tok = strtok(buf, " "); tok && d->prop_count < GRAPH_MAX_PROPS; tok = strtok(NULL, " ")) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        GraphProp *p = &d->props[d->prop_count++];
        snprintf(p->key, sizeof p->key, "%s", tok);
        snprintf(p->value, sizeof p->value, "%s", eq + 1);
    }
}

static const char *fallback_for_param(char kind) {
    switch (kind) {
    case 'e': return "nil";
    case 'c': return "color(255, 255, 255)";
    case '2': return "vector2(0, 0)";
    case '4': return "vector4(0, 0, 0, 0)";
    case 'q': return "quaternion(0, 0, 0, 1)";
    case 'r': return "nil";
    case 'i': return "0";
    default: return default_for(kind);
    }
}

// The pin kind (graph.h) for a function parameter's letter: vectors are '3' only for Vector3
static char pin_kind(char c) {
    switch (c) {
    case 'i': return 'n';
    case '2': case '4': case 'q': case 'c': case 'r': return 'a';
    default: return c;
    }
}

static bool from_function(const ScriptFunction *f, GraphNodeDef *d) {
    memset(d, 0, sizeof *d);
    snprintf(d->type, sizeof d->type, "fn:%s.%s", f->module, f->name);
    snprintf(d->title, sizeof d->title, "%s.%s", f->module, f->name);
    snprintf(d->category, sizeof d->category, "%s", f->module);
    d->from_function = true;
    add_pin(d, "in", '>', false, "");
    char buf[512];
    snprintf(buf, sizeof buf, "%s", f->params);
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        char *colon = strchr(tok, ':');
        if (!colon) continue;
        *colon = 0;
        add_pin(d, tok, pin_kind(colon[1]), false, fallback_for_param(colon[1]));
    }
    add_pin(d, "then", '>', true, "");
    for (int i = 0; f->returns[i]; i++) {
        char name[16];
        snprintf(name, sizeof name, i == 0 ? "result" : "out%d", i);
        add_pin(d, name, pin_kind(f->returns[i]), true, "");
    }
    return true;
}

// ---------- Lookup ----------

bool Graph_FindDef(GraphKind kind, const char *type, GraphNodeDef *out) {
    if (kind == GRAPH_SCRIPT && strncmp(type, "fn:", 3) == 0) {
        const ScriptFunction *f = GraphNode_FindFunction(type + 3);
        return f && from_function(f, out);
    }
    const NodeSrc *s = find_src(kind, type);
    if (!s) return false;
    from_src(s, out);
    return true;
}

int Graph_DefCount(GraphKind kind) {
    return kind == GRAPH_ANIM ? COUNT(anim_nodes) : COUNT(script_nodes) + Script_FunctionCount();
}

bool Graph_DefAt(GraphKind kind, int i, GraphNodeDef *out) {
    if (i < 0) return false;
    if (kind == GRAPH_ANIM) { if (i >= COUNT(anim_nodes)) return false; from_src(&anim_nodes[i], out); return true; }
    if (i < COUNT(script_nodes)) { from_src(&script_nodes[i], out); return true; }
    const ScriptFunction *f = Script_FunctionAt(i - COUNT(script_nodes));
    return f && from_function(f, out);
}

const GraphPin *Graph_DefPin(const GraphNodeDef *d, const char *name) {
    for (int i = 0; i < d->pin_count; i++) if (strcmp(d->pins[i].name, name) == 0) return &d->pins[i];
    return NULL;
}
