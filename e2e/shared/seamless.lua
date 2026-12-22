-- Shared by the seamless_* scenarios.

-- Every scenario names its companion before it loads this file: COMPANION = "Crowd<letters>a", the letters of its e2e-own-character.

function Eventually(condition, timeoutMs, what)
	Assert(WaitUntil(condition, timeoutMs, what), "expected: " .. what)
end

function Sees(name)
	return FindUnitByName(name) ~= nil
end

function Tell(name, message)
	SendChat(message, "whisper", name)
end

-- The own name. After a change of the shard the bot does not ask for it again. The character appears without it, so the realm is asked.
function OwnName()
	if ownName == nil then
		Eventually(function()
			FindUnitByName("")
			return GetName(Me()) ~= ""
		end, 10000, "the own name")
		ownName = GetName(Me())
	end
	return ownName
end

-- The shards of map 0 apart from the own one.
function OtherShards()
	local list, others = GM.GetShards(), {}
	for _, shard in ipairs(list.shards) do
		if shard.map == 0 and shard.id ~= list.own then
			others[#others + 1] = shard.id
		end
	end
	return others, list.own
end

-- Waits until the companion plays in another shard. Returns that shard and the own one.
function WaitForTwoShards()
	GM.Godmode(true)
	OwnName()
	Eventually(function()
		for _, shard in ipairs(GM.GetShards().shards) do
			if shard.map == 0 and shard.players == 0 then
				return false
			end
		end
		return #OtherShards() == 1
	end, 60000, "two shards with players")
	Sleep(1000)
	Assert(not Sees(COMPANION), "the companion should be in the other shard")
	Assert(IsDirect() and IsNodeConnected(), "the player should be connected to the world node itself")
	local others, own = OtherShards()
	return others[1], own
end

-- Joins the group of the companion, whose shard becomes the one of the group.
function JoinGroup()
	Tell(COMPANION, OwnName())
	Eventually(HasPendingPartyInvitation, 15000, "an invitation")
	AcceptPartyInvitation()
end

-- Money given by the world node arrives, so the node takes commands of this character.
function CheckNodeWorks(where)
	local money = GetMoney()
	GM.GiveMoney(7)
	Eventually(function() return GetMoney() == money + 7 end, 10000, where .. ": the world node takes commands")
end

function CheckSeamless(changes, screens, where)
	Assert(GetShardChanges() == changes, where .. ": " .. changes .. " seamless changes expected, got " .. GetShardChanges())
	Assert(GetLoadingScreens() == screens, where .. ": " .. screens .. " loading screens expected, got " .. GetLoadingScreens())
end

function InCombat()
	return math.floor(GetUnitFlags(Me())) % 2 == 1
end

-- Starts a fight that goes on until StopFight.
-- Someone who fights back: a training dummy gives up after five seconds without a hit.
local FOREST_BANDIT = 37

function StartFight()
	local dummy = GM.CreateMonster(FOREST_BANDIT)
	GM.Worldport(0, GetPosX(Me()) + 3, GetPosY(Me()), GetPosZ(Me()), 0)
	TargetUnit(dummy)
	FaceUnit(dummy)
	StartAttack(dummy)
	Eventually(InCombat, 15000, "a fight")
	return dummy
end

function StopFight(dummy)
	StopAttack()
	TargetUnit("0x0")
	GM.DestroyMonster(dummy)
	Eventually(function() return not InCombat() end, 20000, "the end of the fight")
end
