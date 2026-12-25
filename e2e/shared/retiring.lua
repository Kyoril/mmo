-- Shared by the scenarios that retire a world node. They need "-- e2e-stack: retiring" and "-- e2e-kills-server: 1".

dofile("e2e/shared/seamless.lua")

dofile("e2e/shared/rest.lua")

-- The names of the own node and of the other one.
function NodeNames()
	if GetNodePort() % 2 == 0 then
		return "E2EWORLD", "E2EWORLD2"
	end
	return "E2EWORLD2", "E2EWORLD"
end

-- What the realm says about a node, or nil if it is gone.
function NodeInfo(name)
	for node in Rest("/nodes"):gmatch('{[^{}]*}') do
		if node:find('"name":%s*"' .. name .. '"') then
			return {
				state = node:match('"state":%s*"(%a+)"'),
				players = tonumber(node:match('"players":%s*(%d+)')),
				dungeons = tonumber(node:match('"dungeons":%s*(%d+)')),
				text = node,
			}
		end
	end
	return nil
end
