-- Lets scenarios call the REST APIs of the servers.

-- The ports are a fixed distance from the ones of the nodes, see e2e_common.psm1.
local realmPort = GetNodePort() - (GetNodePort() % 2 == 0 and 48 or 49)
local loginPort = realmPort - 2

-- The answer goes through a file of this stack: our Lua has no io.popen on Linux.
local answerPath = os.getenv("MMO_E2E_BUG_DIR") .. "/../rest_answer.txt"

local function Call(port, path, form)
	os.remove(answerPath)
	os.execute('curl -s -m 30 -u mmo-e2e:e2e-secret -o "' .. answerPath .. '" ' .. (form and '-d "' .. form .. '" ' or '') .. '"http://127.0.0.1:' .. port .. path .. '"')
	-- Without a connection there is no file.
	local file = io.open(answerPath)
	local answer = file and file:read("a") or ""
	if file then
		file:close()
	end
	Log(path .. ": " .. answer)
	return answer
end

-- Asks the realm, or orders something if there is a form. Returns the answer as text.
function Rest(path, form)
	return Call(realmPort, path, form)
end

-- The same at the login server.
function LoginRest(path, form)
	return Call(loginPort, path, form)
end
