-- Shared by the scenarios that kill a server. They need the header "-- e2e-kills-server: 1".

local function KillProcess(key, what)
	local file = assert(io.open(os.getenv("MMO_E2E_BUG_DIR") .. "/../pids.json"))
	local pid = file:read("a"):match('"' .. key .. '":%s*(%d+)')
	file:close()
	Log("killing " .. what .. ", process " .. pid)
	if package.config:sub(1, 1) == "\\" then
		os.execute("taskkill /F /PID " .. pid .. " >NUL")
	else
		os.execute("kill -9 " .. pid)
	end
end

-- Kills the world node that listens for players on this port. The first one has the even port, see e2e_common.psm1.
function KillNodeAtPort(port)
	KillProcess(port % 2 == 0 and "world" or "world2", "the world node at port " .. port)
end

-- Kills the realm server, which is the hub on a stack with workers.
function KillHub()
	KillProcess("realm", "the hub")
end

-- Starts the hub again on a stack with workers. Returns when its process runs, which is before it is ready.
function RestartHub()
	Log("starting the hub again")
	local shell = package.config:sub(1, 1) == "\\" and "powershell -ExecutionPolicy Bypass" or "pwsh"
	Assert(os.execute(shell .. ' -NoProfile -File "' .. os.getenv("MMO_E2E_BUG_DIR") .. '/../restart_hub.ps1"'), "the hub should start again")
end

-- Kills the realm worker that listens for players on this port. The first one has the even port as well.
function KillWorkerAtPort(port)
	KillProcess(port % 2 == 0 and "worker1" or "worker2", "the worker at port " .. port)
end
