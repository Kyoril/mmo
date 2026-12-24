-- Shared by the scenarios that retire a world node. They need "-- e2e-stack: retiring" and "-- e2e-kills-server: 1".

dofile("e2e/shared/seamless.lua")

-- Calls the REST API of the realm. Its port is a fixed distance from the ones of the nodes, see e2e_common.psm1.
-- The answer goes through a file of this stack: our Lua has no io.popen on Linux.
local restPort = GetNodePort() - (GetNodePort() % 2 == 0 and 48 or 49)
local answerPath = os.getenv("MMO_E2E_BUG_DIR") .. "/../rest_answer.txt"
function Rest(path, form)
	os.remove(answerPath)
	os.execute('curl -s -m 5 -u mmo-e2e:e2e-secret -o "' .. answerPath .. '" ' .. (form and '-d "' .. form .. '" ' or '') .. 'http://127.0.0.1:' .. restPort .. path)
	-- Without a connection there is no file.
	local file = io.open(answerPath)
	local answer = file and file:read("a") or ""
	if file then
		file:close()
	end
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
