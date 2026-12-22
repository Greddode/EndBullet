-- The "Hide help" button of the UI on this scene. A UI element's own script gets its events as
-- functions: on_pressed(self) when the Button is clicked (see Script > UI in the Lua reference).
-- The elements themselves are entities made in the UI workspace (Ctrl+F4); this script only
-- finds them by name and changes them.

local Help = {}

function Help.start(self)
    self.shown = true
end

function Help.on_pressed(self)
    self.shown = not self.shown
    UI.show(UI.find("UI/Help/Rows/Text"), self.shown)
    UI.set_text(self.entity, self.shown and "Hide help" or "Show help")
end

return Help
