-- Example world object script demonstrating OnUse hook.
-- To try it, remove the comment from the last line and enter the id of a world object.

local script = {}

function script.OnUse(worldObject, player)
    print("[LuaScript] Player " .. player:GetName() .. " used a world object")
end

-- RegisterObjectScript(1, script)
