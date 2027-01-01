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
    // Custom events, functions and macros defined in the graph (their pins come from the node's properties: Graph_NodeDef)
    { "event.custom", "Custom event", "Events", "", ">then", "name=MyEvent params=", "#event" },
    { "event.call",   "Call custom event", "Functions", ">", ">then", "event=", "#ecall" },
    { "func.define",  "Function", "Functions", "", ">then", "name=MyFunction params= returns= locals=", "#func" },
    { "func.return",  "Return", "Functions", ">", "", "of=", "#return" },
    { "func.call",    "Call function", "Functions", ">", ">then", "fn=", "#fcall" },
    { "macro.entry",  "Macro", "Macros", "", ">then", "name=MyMacro inputs= outputs= exits=", "#macro" },
    { "macro.exit",   "Macro exit", "Macros", ">", "", "macro= exit=", "#mexit" },
    { "macro.call",   "Use macro", "Macros", ">", "", "macro=", "#mcall" },
    { "local.get",    "Get local variable", "Variables", "", "value:a", "name=x", "(V.lv_$name)" },
    { "local.set",    "Set local variable", "Variables", "> value:a", ">then", "name=x", "!V.lv_$name = %value" },
    // Dispatchers: a list of custom events that are called together
    { "dispatch.bind",   "Bind event to dispatcher", "Events", "> ", ">then", "dispatcher=OnDone event=", "!self.d = self.d or {}; self.d[$$dispatcher] = self.d[$$dispatcher] or {}; self.d[$$dispatcher][$$event] = true" },
    { "dispatch.unbind", "Unbind event from dispatcher", "Events", "> ", ">then", "dispatcher=OnDone event=", "!if self.d and self.d[$$dispatcher] then self.d[$$dispatcher][$$event] = nil end" },
    { "dispatch.call",   "Call dispatcher", "Events", "> ", ">then", "dispatcher=OnDone params=", "#dispatch" },
    // Arrays (Lua lists, counted from 1), maps and structs
    { "array.make",     "Empty array", "Collections", "", "arr:L", "", "{}" },
    { "array.length",   "Array length", "Collections", "arr:L", "r:n", "", "(#%arr)" },
    { "array.get",      "Get array item", "Collections", "arr:L index:n=1", "item:a", "", "%arr[%index]" },
    { "array.set",      "Set array item", "Collections", "> arr:L index:n=1 value:a", ">then", "", "!%arr[%index] = %value" },
    { "array.add",      "Add to array", "Collections", "> arr:L value:a", ">then", "", "!table.insert(%arr, %value)" },
    { "array.insert",   "Insert into array", "Collections", "> arr:L index:n=1 value:a", ">then", "", "!table.insert(%arr, %index, %value)" },
    { "array.remove_at", "Remove array item", "Collections", "> arr:L index:n=1", ">then item:a", "", "!@item = table.remove(%arr, %index)" },
    { "array.clear",    "Clear array", "Collections", "> arr:L", ">then", "", "!(function(t) for i = #t, 1, -1 do t[i] = nil end end)(%arr)" },
    { "array.sort",     "Sort array", "Collections", "> arr:L", ">then", "", "!table.sort(%arr)" },
    { "array.contains", "Array contains", "Collections", "arr:L value:a", "r:b", "",
      "(function(t, v) for _, x in ipairs(t) do if x == v then return true end end return false end)(%arr, %value)" },
    { "array.find",     "Find in array (0: none)", "Collections", "arr:L value:a", "index:n", "",
      "(function(t, v) for i, x in ipairs(t) do if x == v then return i end end return 0 end)(%arr, %value)" },
    { "array.each",     "For each item of array", "Collections", "> arr:L", ">body >done item:a index:n", "", "#each_array" },
    { "map.make",   "Empty map", "Collections", "", "map:M", "", "{}" },
    { "map.get",    "Get map value", "Collections", "map:M key:a default:a", "value:a", "",
      "(function(t, k, d) local v = t[k] if v == nil then return d end return v end)(%map, %key, %default)" },
    { "map.set",    "Set map value", "Collections", "> map:M key:a value:a", ">then", "", "!%map[%key] = %value" },
    { "map.has",    "Map has key", "Collections", "map:M key:a", "r:b", "", "(%map[%key] ~= nil)" },
    { "map.remove", "Remove map key", "Collections", "> map:M key:a", ">then", "", "!%map[%key] = nil" },
    { "map.count",  "Map size", "Collections", "map:M", "r:n", "", "(function(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end)(%map)" },
    { "map.each",   "For each entry of map", "Collections", "> map:M", ">body >done key:a value:a", "", "#each_map" },
    { "struct.make",  "Make struct", "Collections", "", "s:S", "fields=", "#make" },
    { "struct.break", "Break struct", "Collections", "s:S", "", "fields=", "#break" },
    { "struct.get",   "Get struct field", "Collections", "s:S", "value:a", "field=x", "(%s).$field" },
    { "struct.set",   "Set struct field", "Collections", "> s:S value:a", ">then", "field=x", "!(%s).$field = %value" },
    // Tidying the graph
    { "reroute",      "Reroute", "Other", "in:a", "out:a", "", "#reroute" },
    { "reroute.flow", "Reroute (flow)", "Other", ">", ">then", "", "#reroute" },
    { "comment",      "Comment box", "Other", "", "", "text=Comment w=320 h=180", "#comment" },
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
// Shader graphs. A pin's fallback is a value ("0.5", "1,1,1") or one of the names uv, world, normal, time.
static const NodeSrc shader_nodes[] = {
    { "out.surface", "Surface", "Result",
      "albedo:3=1,1,1 metallic:n=0 roughness:n=0.6 normal:3=0,0,1 bump:n=0 emission:3=0,0,0 occlusion:n=1 opacity:n=1 cutoff:n=0 coat:n=0 coat_roughness:n=0.1 translucency:n=0 subsurface:n=0 subsurface_color:3=1,0.35,0.2 subsurface_radius:n=0.01 offset:3=0,0,0", "", "lit=yes", "#surface" },
    // What the material says
    { "mat.values",  "Material values", "Material", "", "rgb:3 x:n y:n z:n w:n", "name=Values slot=1 value=1,1,1,1",
      "SG_PARAM_$slot.rgb|SG_PARAM_$slot.x|SG_PARAM_$slot.y|SG_PARAM_$slot.z|SG_PARAM_$slot.w" },
    { "mat.texture", "Texture", "Material", "uv:2=uv", "rgb:3 r:n g:n b:n a:n", "name=Texture map=1 file=",
      "float4 t_%# = SG_TEX_$map(%uv);~t_%#.rgb|t_%#.r|t_%#.g|t_%#.b|t_%#.a" },
    { "mat.normal_map", "Normal map", "Material", "uv:2=uv strength:n=1", "normal:3", "name=Normals map=2 file=",
      "float3 t_%# = SG_TEX_$map(%uv).xyz * 2.0 - 1.0;~float3(t_%#.xy * %strength, t_%#.z)" },
    { "mat.triplanar", "Texture from three sides", "Material", "position:3=world scale:n=1 sharpness:n=4", "rgb:3 r:n", "name=Texture map=1 file=",
      "float3 w_%# = pow(abs(normalize(sg_N)), float3(%sharpness, %sharpness, %sharpness)); w_%# = w_%# / (w_%#.x + w_%#.y + w_%#.z); float3 p_%# = %position * %scale; "
      "float3 t_%# = SG_TEX_$map(p_%#.zy).rgb * w_%#.x + SG_TEX_$map(p_%#.xz).rgb * w_%#.y + SG_TEX_$map(p_%#.xy).rgb * w_%#.z;~t_%#|t_%#.r" },
    // Where and when
    { "in.uv",       "Texture coordinates", "Input", "", "uv:2 u:n v:n", "", "sg_uv|sg_uv.x|sg_uv.y" },
    { "in.world",    "Position in the world", "Input", "", "position:3 x:n y:n z:n", "", "sg_P|sg_P.x|sg_P.y|sg_P.z" },
    { "in.local",    "Position in the model", "Input", "", "position:3 x:n y:n z:n", "", "sg_local|sg_local.x|sg_local.y|sg_local.z" },
    { "in.origin",   "The model's place", "Input", "", "position:3", "", "sg_origin" },
    { "in.normal",   "Surface direction", "Input", "", "normal:3 up:n", "", "normalize(sg_N)|normalize(sg_N).y" },
    { "in.view",     "Direction to the camera", "Input", "", "direction:3 distance:n", "", "normalize(sg_eye - sg_P)|length(sg_eye - sg_P)" },
    { "in.color",    "Vertex colour", "Input", "", "rgb:3 a:n", "", "sg_color.rgb|sg_color.a" },
    { "in.time",     "Time (seconds)", "Input", "", "time:n sine:n", "", "userTime|sin(userTime)" },
    { "scene.behind", "What is behind it", "Input", "shift:2=0,0", "rgb:3 distance:n gap:n", "",
      "float4 s_%# = sg_behind(sg_at + %shift);~s_%#.rgb|s_%#.a|s_%#.a - sg_deep" },
    { "in.fresnel",  "Edge glow (fresnel)", "Input", "power:n=3", "amount:n", "", "pow(1.0 - saturate(dot(normalize(sg_N), normalize(sg_eye - sg_P))), max(%power, 0.01))" },
    // Values
    { "const.number", "Number", "Values", "", "value:n", "value=0.5", "#value" },
    { "const.color",  "Colour", "Values", "", "rgb:3", "value=1,1,1", "#value" },
    { "const.vector", "Vector", "Values", "", "xyz:3", "value=0,0,0", "#value" },
    { "const.vector2", "Two numbers", "Values", "", "xy:2", "value=0,0", "#value" },
    // Maths, on numbers, pairs and colours alike
    { "math.add", "Add",      "Math", "a:a=0 b:a=0", "r:a", "", "%a + %b" },
    { "math.sub", "Subtract", "Math", "a:a=0 b:a=0", "r:a", "", "%a - %b" },
    { "math.mul", "Multiply", "Math", "a:a=1 b:a=1", "r:a", "", "%a * %b" },
    { "math.div", "Divide",   "Math", "a:a=1 b:a=1", "r:a", "", "%a / %b" },
    { "math.lerp", "Mix (lerp)", "Math", "a:a=0 b:a=1 t:n=0.5", "r:a", "", "lerp(%a, %b, %t)" },
    { "math.pow", "Power",    "Math", "a:a=1 b:a=2", "r:a", "", "pow(max(%a, 0.0), %b)" },
    { "math.min", "Min",      "Math", "a:a=0 b:a=0", "r:a", "", "min(%a, %b)" },
    { "math.max", "Max",      "Math", "a:a=0 b:a=0", "r:a", "", "max(%a, %b)" },
    { "math.clamp", "Clamp",  "Math", "v:a=0 lo:n=0 hi:n=1", "r:a", "", "clamp(%v, %lo, %hi)" },
    { "math.invert", "One minus", "Math", "a:a=0", "r:a", "", "1.0 - %a" },
    { "math.negate", "Negate", "Math", "a:a=0", "r:a", "", "-%a" },
    { "math.abs", "Abs",      "Math", "a:a=0", "r:a", "", "abs(%a)" },
    { "math.floor", "Floor",  "Math", "a:a=0", "r:a", "", "floor(%a)" },
    { "math.frac", "Fraction", "Math", "a:a=0", "r:a", "", "frac(%a)" },
    { "math.mod", "Remainder", "Math", "a:a=0 b:a=1", "r:a", "", "%a - %b * floor(%a / %b)" },
    { "math.sqrt", "Square root", "Math", "a:a=0", "r:a", "", "sqrt(max(%a, 0.0))" },
    { "math.sin", "Sin",      "Math", "a:a=0", "r:a", "", "sin(%a)" },
    { "math.cos", "Cos",      "Math", "a:a=0", "r:a", "", "cos(%a)" },
    { "math.step", "Step (0 below the edge, 1 above)", "Math", "edge:n=0.5 v:n=0", "r:n", "", "step(%edge, %v)" },
    { "math.smoothstep", "Smooth step", "Math", "from:n=0 to:n=1 v:n=0", "r:n", "", "smoothstep(%from, %to, %v)" },
    { "math.remap", "Remap a range", "Math", "v:a=0 from_lo:n=0 from_hi:n=1 to_lo:n=0 to_hi:n=1", "r:a", "",
      "(%v - %from_lo) / (%from_hi - %from_lo) * (%to_hi - %to_lo) + %to_lo" },
    { "math.code", "Your own expression of a, b, c", "Math", "a:a=0 b:a=0 c:a=0", "r:3 x:n", "code=a*b+c", "#code" },
    // Vectors
    { "vec.make",  "Combine", "Vector", "x:n=0 y:n=0 z:n=0", "xyz:3 xy:2", "", "float3(%x, %y, %z)|float2(%x, %y)" },
    { "vec.split", "Split",   "Vector", "v:3=0,0,0", "x:n y:n z:n xy:2 xz:2", "", "%v.x|%v.y|%v.z|%v.xy|%v.xz" },
    { "vec.dot",   "Dot",     "Vector", "a:3=0,0,1 b:3=0,0,1", "r:n", "", "dot(%a, %b)" },
    { "vec.cross", "Cross",   "Vector", "a:3=1,0,0 b:3=0,1,0", "r:3", "", "cross(%a, %b)" },
    { "vec.length", "Length", "Vector", "v:a=0", "r:n", "", "length(%v)" },
    { "vec.distance", "Distance", "Vector", "a:3=0,0,0 b:3=0,0,0", "r:n", "", "length(%a - %b)" },
    { "vec.normalize", "Normalize", "Vector", "v:3=0,1,0", "r:3", "", "%v / max(length(%v), 0.00001)" },
    // Texture coordinates
    { "uv.tile",   "Tile and shift", "Coordinates", "uv:2=uv tiling:2=1,1 offset:2=0,0", "r:2", "", "%uv * %tiling + %offset" },
    { "uv.scroll", "Scroll", "Coordinates", "uv:2=uv speed:2=0.1,0", "r:2", "", "%uv + frac(%speed * userTime)" },
    { "uv.rotate", "Turn",   "Coordinates", "uv:2=uv centre:2=0.5,0.5 degrees:n=0", "r:2", "",
      "float2 d_%# = %uv - %centre; float s_%# = sin(%degrees * 0.01745329), c_%# = cos(%degrees * 0.01745329);~float2(d_%#.x * c_%# - d_%#.y * s_%#, d_%#.x * s_%# + d_%#.y * c_%#) + %centre" },
    { "uv.polar",  "Polar (angle, distance)", "Coordinates", "uv:2=uv centre:2=0.5,0.5", "r:2 angle:n distance:n", "",
      "float2 d_%# = %uv - %centre; float a_%# = sg_angle(d_%#.y, d_%#.x) / 6.2831853 + 0.5;~float2(a_%#, length(d_%#))|a_%#|length(d_%#)" },
    // Patterns
    { "pat.noise",  "Noise", "Pattern", "position:3=uv scale:n=5 detail:n=3", "value:n", "", "sg_fbm(%position * %scale, %detail)" },
    { "pat.cells",  "Cells", "Pattern", "position:3=uv scale:n=5", "distance:n edge:n cell:n", "", "float3 t_%# = sg_cells(%position * %scale);~t_%#.x|t_%#.y|t_%#.z" },
    { "pat.checker", "Checkerboard", "Pattern", "uv:2=uv scale:n=8", "value:n", "", "float2 t_%# = floor(%uv * %scale);~frac((t_%#.x + t_%#.y) * 0.5) * 2.0" },
    { "pat.stripes", "Stripes", "Pattern", "v:n=0 scale:n=8 width:n=0.5", "value:n", "", "step(frac(%v * %scale), %width)" },
    { "pat.bricks", "Bricks", "Pattern", "uv:2=uv scale:2=4,8 gap:n=0.05", "brick:n random:n", "",
      "float2 b_%# = %uv * %scale; b_%#.x += frac(floor(b_%#.y) * 0.5); float2 c_%# = floor(b_%#), f_%# = min(b_%# - c_%#, 1.0 - (b_%# - c_%#)) * float2(1.0, %scale.x / max(%scale.y, 0.001)) * 2.0;"
      "~step(%gap, min(f_%#.x, f_%#.y))|sg_hash(float3(c_%#, 7.0))" },
    { "pat.random", "Random by place", "Pattern", "position:3=uv", "value:n", "", "sg_hash(floor(%position))" },
    // Colour
    { "col.saturation", "Saturation", "Colour", "rgb:3=1,1,1 amount:n=1", "r:3", "", "float g_%# = dot(%rgb, float3(0.2126, 0.7152, 0.0722));~lerp(float3(g_%#, g_%#, g_%#), %rgb, %amount)" },
    { "col.contrast", "Contrast", "Colour", "rgb:3=1,1,1 amount:n=1", "r:3", "", "(%rgb - 0.5) * %amount + 0.5" },
    { "col.gradient", "Gradient of three colours", "Colour", "t:n=0 low:3=0,0,0 middle:3=0.5,0.5,0.5 high:3=1,1,1", "rgb:3", "",
      "lerp(lerp(%low, %middle, saturate(%t * 2.0)), %high, saturate(%t * 2.0 - 1.0))" },
    { "col.hue", "Turn the hue", "Colour", "rgb:3=1,1,1 degrees:n=0", "r:3", "",
      "float s_%# = sin(%degrees * 0.01745329), c_%# = cos(%degrees * 0.01745329); float3 k_%# = float3(0.57735, 0.57735, 0.57735);~%rgb * c_%# + cross(k_%#, %rgb) * s_%# + k_%# * (dot(k_%#, %rgb) * (1.0 - c_%#))" },
    { "col.overlay", "Overlay", "Colour", "a:3=0.5,0.5,0.5 b:3=0.5,0.5,0.5", "rgb:3", "",
      "lerp(%a * %b * 2.0, 1.0 - (1.0 - %a) * (1.0 - %b) * 2.0, step(float3(0.5, 0.5, 0.5), %a))" },
};
// clang-format on

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const NodeSrc *table(GraphKind kind, int *n) {
    switch (kind) {
    case GRAPH_ANIM:   *n = COUNT(anim_nodes);   return anim_nodes;
    case GRAPH_SHADER: *n = COUNT(shader_nodes); return shader_nodes;
    default:           *n = COUNT(script_nodes); return script_nodes;
    }
}

static const NodeSrc *find_src(GraphKind kind, const char *type) {
    int n;
    const NodeSrc *list = table(kind, &n);
    for (int i = 0; i < n; i++) if (strcmp(list[i].type, type) == 0) return &list[i];
    return NULL;
}

const char *GraphNode_Template(const char *type) {
    const NodeSrc *s = find_src(GRAPH_SCRIPT, type);
    return s ? s->emit : NULL;
}

const char *GraphNode_ShaderTemplate(const char *type) {
    const NodeSrc *s = find_src(GRAPH_SHADER, type);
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
    case 'L': case 'M': case 'S': return "{}";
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
    char buf[400];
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
    d->per_graph = strcmp(s->type, "func.call") == 0 || strcmp(s->type, "macro.call") == 0 || strcmp(s->type, "event.call") == 0;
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
    int n;
    table(kind, &n);
    return kind == GRAPH_SCRIPT ? n + Script_FunctionCount() : n;
}

bool Graph_DefAt(GraphKind kind, int i, GraphNodeDef *out) {
    if (i < 0) return false;
    if (kind != GRAPH_SCRIPT) {
        int n;
        const NodeSrc *list = table(kind, &n);
        if (i >= n) return false;
        from_src(&list[i], out);
        return true;
    }
    if (i < COUNT(script_nodes)) { from_src(&script_nodes[i], out); return true; }
    const ScriptFunction *f = Script_FunctionAt(i - COUNT(script_nodes));
    return f && from_function(f, out);
}

const GraphPin *Graph_DefPin(const GraphNodeDef *d, const char *name) {
    for (int i = 0; i < d->pin_count; i++) if (strcmp(d->pins[i].name, name) == 0) return &d->pins[i];
    return NULL;
}


// ---------- Nodes whose pins come from the graph ----------

static const GraphNode *find_named(const Graph *g, const char *type, const char *key, const char *name) {
    const GraphNode *found = NULL;
    int count = 0;
    for (int i = 0; i < g->node_count; i++) {
        if (strcmp(g->nodes[i].type, type) != 0) continue;
        if (name[0] && strcmp(Graph_Prop(&g->nodes[i], key), name) == 0) return &g->nodes[i];
        found = &g->nodes[i];
        count++;
    }
    return !name[0] && count == 1 ? found : NULL;
}

const GraphNode *Graph_FindDefinition(const Graph *g, const char *definition_type, const char *name) {
    return find_named(g, definition_type, "name", name);
}

// "then done" as flow outputs
static void flow_exits(GraphNodeDef *d, const char *names) {
    char buf[96];
    snprintf(buf, sizeof buf, "%s", names);
    bool any = false;
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) { add_pin(d, tok, '>', true, ""); any = true; }
    if (!any) add_pin(d, "then", '>', true, "");
}

bool Graph_NodeDef(const Graph *g, const GraphNode *n, GraphNodeDef *d) {
    if (!Graph_FindDef(g->kind, n->type, d)) return false;
    if (g->kind != GRAPH_SCRIPT) return true;
    const char *t = n->type;
    if (strcmp(t, "func.define") == 0) {
        read_pins(d, Graph_Prop(n, "params"), true);
    } else if (strcmp(t, "func.return") == 0) {
        const GraphNode *f = find_named(g, "func.define", "name", Graph_Prop(n, "of"));
        if (f) read_pins(d, Graph_Prop(f, "returns"), false);
    } else if (strcmp(t, "func.call") == 0) {
        const GraphNode *f = find_named(g, "func.define", "name", Graph_Prop(n, "fn"));
        snprintf(d->title, sizeof d->title, "Call %.40s", Graph_Prop(n, "fn")[0] ? Graph_Prop(n, "fn") : "function");
        if (f) { read_pins(d, Graph_Prop(f, "params"), false); read_pins(d, Graph_Prop(f, "returns"), true); }
    } else if (strcmp(t, "macro.entry") == 0) {
        read_pins(d, Graph_Prop(n, "inputs"), true);
    } else if (strcmp(t, "macro.exit") == 0) {
        const GraphNode *m = find_named(g, "macro.entry", "name", Graph_Prop(n, "macro"));
        if (m) read_pins(d, Graph_Prop(m, "outputs"), false);
    } else if (strcmp(t, "macro.call") == 0) {
        const GraphNode *m = find_named(g, "macro.entry", "name", Graph_Prop(n, "macro"));
        snprintf(d->title, sizeof d->title, "Use %.40s", Graph_Prop(n, "macro")[0] ? Graph_Prop(n, "macro") : "macro");
        if (m) { read_pins(d, Graph_Prop(m, "inputs"), false); flow_exits(d, Graph_Prop(m, "exits")); read_pins(d, Graph_Prop(m, "outputs"), true); }
    } else if (strcmp(t, "event.custom") == 0) {
        read_pins(d, Graph_Prop(n, "params"), true);
    } else if (strcmp(t, "event.call") == 0) {
        const GraphNode *e = find_named(g, "event.custom", "name", Graph_Prop(n, "event"));
        snprintf(d->title, sizeof d->title, "Call event %.34s", Graph_Prop(n, "event")[0] ? Graph_Prop(n, "event") : "?");
        if (e) read_pins(d, Graph_Prop(e, "params"), false);
    } else if (strcmp(t, "dispatch.call") == 0) {
        read_pins(d, Graph_Prop(n, "params"), false);
        snprintf(d->title, sizeof d->title, "Call dispatcher %.24s", Graph_Prop(n, "dispatcher"));
    } else if (strcmp(t, "struct.make") == 0) {
        read_pins(d, Graph_Prop(n, "fields"), false);
    } else if (strcmp(t, "struct.break") == 0) {
        read_pins(d, Graph_Prop(n, "fields"), true);
    }
    return true;
}

bool Graph_UserDefAt(const Graph *g, int index, GraphUserDef *out) {
    static const struct { const char *define, *call, *prop, *verb; } kinds[] = {
        { "func.define", "func.call", "fn", "Call" }, { "macro.entry", "macro.call", "macro", "Use" }, { "event.custom", "event.call", "event", "Call event" },
    };
    int at = 0;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < g->node_count; i++) {
            if (strcmp(g->nodes[i].type, kinds[k].define) != 0) continue;
            const char *name = Graph_Prop(&g->nodes[i], "name");
            if (!name[0] || at++ != index) continue;
            memset(out, 0, sizeof *out);
            snprintf(out->type, sizeof out->type, "%s", kinds[k].call);
            snprintf(out->prop, sizeof out->prop, "%s", kinds[k].prop);
            snprintf(out->name, sizeof out->name, "%s", name);
            snprintf(out->title, sizeof out->title, "%s %.30s", kinds[k].verb, name);
            return true;
        }
    return false;
}

void Graph_RenameUser(Graph *g, const char *definition_type, const char *old_name, const char *new_name) {
    const char *type_a = NULL, *key_a = NULL, *type_b = NULL, *key_b = NULL;
    if (strcmp(definition_type, "func.define") == 0) { type_a = "func.call"; key_a = "fn"; type_b = "func.return"; key_b = "of"; }
    else if (strcmp(definition_type, "macro.entry") == 0) { type_a = "macro.call"; key_a = "macro"; type_b = "macro.exit"; key_b = "macro"; }
    else if (strcmp(definition_type, "event.custom") == 0) { type_a = "event.call"; key_a = "event"; type_b = "dispatch.bind"; key_b = "event"; }
    else return;
    for (int i = 0; i < g->node_count; i++) {
        GraphNode *n = &g->nodes[i];
        if (strcmp(n->type, type_a) == 0 && strcmp(Graph_Prop(n, key_a), old_name) == 0) Graph_SetProp(n, key_a, new_name);
        else if (type_b && strcmp(n->type, type_b) == 0 && strcmp(Graph_Prop(n, key_b), old_name) == 0) Graph_SetProp(n, key_b, new_name);
        if (type_b && strcmp(definition_type, "event.custom") == 0 && strcmp(n->type, "dispatch.unbind") == 0 && strcmp(Graph_Prop(n, "event"), old_name) == 0)
            Graph_SetProp(n, "event", new_name);
    }
}
