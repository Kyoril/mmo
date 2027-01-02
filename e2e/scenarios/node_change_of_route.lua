-- e2e-stack: shards
-- e2e-own-character: ncr
-- e2e-companions: 1 shards_group
-- e2e-timeout: 240
--
-- Players connect to the first world node themselves and reach the second one through the realm. Changing
-- the shard changes the way, in both directions, and everything goes on working, pings included.

local function Shards()
	local list, others = GM.GetShards(), {}
	for _, shard in ipairs(list.shards) do
		if shard.map == 0 and shard.id ~= list.own then
			others[#others + 1] = shard.id
		end
	end
	return list.own, others
end

GM.Godmode(true)
Assert(WaitUntil(function() local _, others = Shards(); return #others == 1 end, 60000, "two shards"), "there should be two shards")

-- Every route is measured: a new node starts without a latency.
SetMeasuring(true)
local function AssertLatency(where)
	Assert(WaitUntil(function() return GetRealmLatency() >= 0 and GetNodeLatency() >= 0 end, 10000, "pings"), where .. ": both servers should answer pings")
	Assert(GetRealmLatency() < 2000 and GetNodeLatency() < 2000, where .. ": latency of realm and node " .. GetRealmLatency() .. " / " .. GetNodeLatency())
end
AssertLatency("at the beginning")

local money = GetMoney()
for round = 1, 4 do
	local wasDirect = IsDirect()
	local own, others = Shards()
	GM.GotoShard(others[1])
	Assert(WaitUntil(function()
		return IsDirect() ~= wasDirect and IsNodeConnected() == IsDirect() and UnitExists(Me()) and (GM.GetShards().own ~= own)
	end, 30000, "the other shard"), "round " .. round .. ": the character should reach the other shard over the other way")

	GM.GiveMoney(round)
	money = money + round
	Assert(WaitUntil(function() return GetMoney() == money end, 10000, "money"), "round " .. round .. ": the money should be right")
	AssertLatency("round " .. round)
end
GM.Godmode(false)
