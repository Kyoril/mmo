-- Shared by the merge_* and crash_* scenarios. They run on a "merging" stack with three companions "seamless":
-- the player and COMPANION end up alone in one shard each. Those named in STAYS (letters) join the player,
-- the others leave the game. Set COMPANION before loading this file, see seamless.lua.
dofile("e2e/shared/seamless.lua")

function Companion(letter)
	return COMPANION:sub(1, -2) .. letter
end

-- The players in every shard of map 0, the number of these shards, how many are open and how many players they have.
function PlayersPerShard()
	local players, count, open, sum = {}, 0, 0, 0
	for _, shard in ipairs(GM.GetShards().shards) do
		if shard.map == 0 then
			players[shard.id] = shard.players
			count = count + 1
			sum = sum + shard.players
			if shard.state == "open" then
				open = open + 1
			end
		end
	end
	return players, count, open, sum
end

function ShardState(id)
	for _, shard in ipairs(GM.GetShards().shards) do
		if shard.id == id then
			return shard.state
		end
	end
	return "gone"
end

-- A companion that has just entered the world misses what is said to it.
function Repeatedly(order, isDone, what)
	for _ = 1, 6 do
		order()
		if WaitUntil(isDone, 5000, what) then
			return
		end
	end
	Assert(false, "expected: " .. what)
end

-- Returns the own shard, which the scenario closes, and the other one.
function SetUpShards(stays)
	stays = stays or ""
	GM.Godmode(true)
	OwnName()
	-- A shard that is still being created has players already, but whoever is sent there comes back.
	Eventually(function()
		local _, _, open, sum = PlayersPerShard()
		return sum == 4 and open == 2
	end, 60000, "four players in two open shards")

	local others, own = OtherShards()
	local other = others[1]
	Repeatedly(function() Tell(COMPANION, "goto " .. other) end, function() return not Sees(COMPANION) end, "the companion in the other shard")
	-- Somebody on the way is counted in neither shard for a moment.
	Eventually(function() return select(4, PlayersPerShard()) == 4 end, 10000, "the companion's arrival")
	local remaining = 4
	for _, letter in ipairs({ "b", "c" }) do
		local isStaying = stays:find(letter) ~= nil
		if not isStaying then
			remaining = remaining - 1
		end
		Repeatedly(function() Tell(Companion(letter), isStaying and "goto " .. own or "quit") end, function()
			local players = PlayersPerShard()
			if isStaying then
				return Sees(Companion(letter))
			end
			return players[own] + players[other] == remaining
		end, "companion " .. letter .. " in its place")
	end
	Eventually(function()
		local players = PlayersPerShard()
		return players[own] == 1 + #stays and players[other] == 1
	end, 10000, "the players in their shards")
	return own, other
end

function IsClosing()
	return GetWorldClosing().type == "countdown" or GetWorldClosing().type == "group" or GetWorldClosing().type == "failed"
end

function Close(shard, seconds)
	GM.CloseShard(shard, seconds)
	Eventually(IsClosing, 5000, "the notice")
	Assert(GetWorldClosing().seconds <= seconds and GetWorldClosing().seconds >= seconds - 5,
		"the notice should name " .. seconds .. " seconds, not " .. GetWorldClosing().seconds)
	Assert(ShardState(shard) == "draining", "the shard should be closing, is " .. ShardState(shard))
end

-- After the move: the character is with the companion, the notice is gone and so is the shard.
function CheckMoved(own, other, screens)
	Eventually(function() return UnitExists(Me()) and Sees(COMPANION) end, 60000, "the companion's shard")
	Assert(GM.GetShards().own == other, "the player should be in the other shard")
	CheckSeamless(1 - screens, screens, "after the move")
	Eventually(function() return GetWorldClosing().type == "ended" end, 5000, "the end of the notice")
	Eventually(function() return ShardState(own) == "gone" end, 20000, "the end of the shard")
	CheckNodeWorks("after the move")
end
