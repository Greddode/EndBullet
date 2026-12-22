-- A small Lua add-on (see editor/addons/lua_addon.h for everything `editor` can do).
-- Copy this folder to <project>/addons/hello_lua/ and turn it on in the Add-ons panel.
local clicks = 0
local note = "type a note"
local loud = false
local size = 1.0

editor.add_action{
    id = "say",
    label = "Say hello (Lua)",
    run = function()
        editor.log("Hello from Lua: " .. #editor.selection() .. " selected")
    end,
}
editor.add_menu_item("Tools", "Say hello (Lua)", "say")

editor.add_action{
    id = "make_marker",
    label = "Create marker (Lua)",
    run = function()
        local e = editor.create_entity("Marker")      -- one undo step
        editor.select(e)
    end,
}
editor.add_menu_item("Create", "Marker (Lua)", "make_marker")

editor.add_panel("panel", "Hello Lua", function(ui)
    ui.label("Clicked " .. clicks .. " times")
    if ui.button("Click me") then clicks = clicks + 1 end
    loud = ui.checkbox("Loud", loud)
    size = ui.slider("Size", size, 0.5, 4)
    ui.separator()
    note = ui.input("note", note)
    if ui.button("Save note to hello_lua_note.txt") then
        editor.write_file("hello_lua_note.txt", note .. (loud and "!" or ""))
        editor.log("Saved the note (size " .. string.format("%.2f", size) .. ")")
    end
end)

editor.on("project_opened", function() editor.log("hello_lua: project opened") end)
