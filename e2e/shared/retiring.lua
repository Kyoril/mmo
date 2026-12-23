-- Shared by the scenarios that retire a world node. They need "-- e2e-stack: retiring" and "-- e2e-kills-server: 1".

dofile("e2e/shared/seamless.lua")

-- Calls the REST API of the realm. Its port is a fixed distance from the ones of the nodes, see e2e_common.psm1.
local restPort = GetNodePort() - (GetNodePort() % 2 == 0 and 48 or 49)
function Rest(path, form)
	local pipe = assert(io.popen('curl -s -m 5 -u mmo-e2e:e2e-secret ' .. (form and '-d "' .. form .. '" ' or '') .. 'http://127.0.0.1:' .. restPort .. path))
	local answer = pipe:read("a")
	pipe:close()
	Log(path .. ": " .. answer)
	return answer
end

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
