-- Shared by the scenarios on a realm of a hub and two workers ("-- e2e-stack: workers").
dofile("e2e/shared/rest.lua")

function Eventually(condition, timeoutMs, what)
	Assert(WaitUntil(condition, timeoutMs, what), "expected: " .. what)
end

-- The number of players by the port of the worker.
function PlayersOnWorkers()
	local players = {}
	for worker in Rest("/workers"):gmatch("{([^{}]*)}") do
		players[tonumber(worker:match('"port":(%d+)'))] = tonumber(worker:match('"players":(%d+)'))
	end
	return players
end

-- Waits until the workers at the two ports have that many players.
function ExpectPlayers(port, count, otherPort, otherCount)
	-- One request a second, for the workers do not tell more often.
	for _ = 1, 10 do
		local players = PlayersOnWorkers()
		if players[port] == count and players[otherPort] == otherCount then
			return
		end
		Sleep(1000)
	end
	Fail("expected " .. count .. " players at port " .. port .. " and " .. otherCount .. " at port " .. otherPort)
end

-- The ports of the two workers are next to each other, see e2e_common.psm1.
function OtherWorker(port)
	return port % 2 == 0 and port + 1 or port - 1
end
