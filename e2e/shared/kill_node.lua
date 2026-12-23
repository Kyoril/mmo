-- Shared by the scenarios that kill a world node. They need the header "-- e2e-kills-server: 1".

-- Kills the world node that listens for players on this port. The first one has the even port, see e2e_common.psm1.
function KillNodeAtPort(port)
	local file = assert(io.open(os.getenv("MMO_E2E_BUG_DIR") .. "/../pids.json"))
	local text = file:read("a")
	file:close()
	local pid = text:match(port % 2 == 0 and '"world":%s*(%d+)' or '"world2":%s*(%d+)')
	Log("killing the world node at port " .. port .. ", process " .. pid)
	if package.config:sub(1, 1) == "\\" then
		os.execute("taskkill /F /PID " .. pid .. " >NUL")
	else
		os.execute("kill -9 " .. pid)
	end
end
