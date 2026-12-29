// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_service.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <ranges>
#include <algorithm>
#include <limits>
#include <utility>

namespace mmo
{
	namespace
	{
		ShardLimits sanitizeLimits(ShardLimits limits)
		{
			limits.maxShardsPerMap = std::max<uint32>(limits.maxShardsPerMap, 1);
			limits.softLimit = std::max<uint32>(limits.softLimit, 1);
			limits.hardLimit = std::max(limits.hardLimit, limits.softLimit);
			return limits;
		}
	}

	ShardService::ShardService(const ShardLimits& limits, IShardNodeLink& link, ICharacterMover& mover, RelationLookup relation, std::function<GameTime()> now)
		: m_limits(sanitizeLimits(limits))
		, m_link(link)
		, m_mover(mover)
		, m_relation(std::move(relation))
		, m_now(std::move(now))
		, m_directory([this](const uint64 characterGuid) { OnCharacterChanged(characterGuid); }, [this](const NodeId node) { OnPlaceFreed(node); })
	{
	}

	void ShardService::PlaceInGame(const PlacementRequest& request, InGameCallback callback)
	{
		Assignment assignment;
		assignment.request = request;
		assignment.callback = [callback = std::move(callback)](const LoginResult& result)
		{
			const auto* placement = std::get_if<Placement>(&result);
			callback(placement ? std::optional(*placement) : std::nullopt);
		};
		Assign(std::move(assignment));

		// The place the character had before is free now.
		ServeQueue();
	}

	void ShardService::HoldInGame(const PlacementRequest& request, std::function<void(bool isHeld)> callback)
	{
		Assignment assignment;
		assignment.request = request;
		assignment.isHold = true;
		assignment.callback = [callback = std::move(callback)](const LoginResult& result) { callback(std::holds_alternative<Placement>(result)); };
		const InstanceId before = m_directory.GetReservation(request.characterGuid);
		DropWaiting(request.characterGuid);
		Hold(std::move(assignment));
		ServeFreedPlace(request.characterGuid, before);
	}

	bool ShardService::HoldIn(const uint64 characterGuid, const InstanceId shard)
	{
		const std::optional<ShardDirectory::Location> location = m_directory.Locate(shard);
		if (!location || location->state == ShardState::Creating)
		{
			return false;
		}

		const InstanceId before = m_directory.GetReservation(characterGuid);
		DropWaiting(characterGuid);
		ReserveForDeparture(characterGuid, shard);
		m_departures[characterGuid] = m_now() + HeldPlaceTime;
		ServeFreedPlace(characterGuid, before);
		return true;
	}

	void ShardService::ServeFreedPlace(const uint64 characterGuid, const InstanceId& before)
	{
		if (!before.is_nil() && m_directory.GetReservation(characterGuid) != before)
		{
			ServeQueue();
		}
	}

	void ShardService::DropHeld(const uint64 characterGuid)
	{
		if (ForgetDeparture(characterGuid))
		{
			m_directory.ClearReservation(characterGuid);
			ServeQueue();
		}
	}

	bool ShardService::CanHostDungeon(const uint64 characterGuid, const MapId mapId) const
	{
		return ChooseNode(m_directory.BuildNodes(mapId, characterGuid), 0).has_value();
	}

	void ShardService::Hold(Assignment assignment)
	{
		const PlacementRequest& request = assignment.request;
		const uint64 characterGuid = request.characterGuid;
		if (ForgetDeparture(characterGuid))
		{
			m_directory.ClearReservation(characterGuid);
		}

		const std::optional<ShardDirectory::Location> place = m_directory.Locate(m_directory.GetReservation(characterGuid));
		if (place && place->mapId == request.mapId && place->state != ShardState::Draining)
		{
			assignment.callback(Placement{ place->node, m_directory.GetReservation(characterGuid) });
			return;
		}

		const InGamePlan plan = PlanInGame(BuildInput(request, GetGroupInfo(request)));
		if (const auto* join = std::get_if<JoinShard>(&plan))
		{
			const InstanceId shard = join->id;
			ReserveForDeparture(characterGuid, shard);
			if (m_directory.Locate(shard)->state == ShardState::Creating)
			{
				m_waiting[shard].push_back(std::move(assignment));
			}
			else
			{
				Answer(assignment, shard);
			}
		}
		else if (const auto* open = std::get_if<OpenShard>(&plan))
		{
			const MapId mapId = request.mapId;
			const InstanceId shard = m_directory.AddShard(mapId, open->node, m_now());
			ReserveForDeparture(characterGuid, shard);
			m_waiting[shard].push_back(std::move(assignment));
			OrderShard(open->node, shard, mapId);
		}
		else
		{
			WLOG("No world node hosts map " << request.mapId << " for character " << log_hex_digit(characterGuid) << ", which stays where it is");
			assignment.callback(NoNode{});
		}
	}

	void ShardService::ReserveForDeparture(const uint64 characterGuid, const InstanceId shard)
	{
		CancelMove(characterGuid);
		m_heldFor.erase(characterGuid);
		m_directory.Reserve(characterGuid, shard);
		m_departures[characterGuid] = 0;
	}

	bool ShardService::ForgetDeparture(const uint64 characterGuid)
	{
		if (m_departures.erase(characterGuid) == 0)
		{
			return false;
		}
		DropWaiting(characterGuid);
		return true;
	}

	void ShardService::ForgetLostDepartures()
	{
		std::erase_if(m_departures, [this](const auto& entry) { return m_directory.GetReservation(entry.first).is_nil(); });
	}

	void ShardService::UpdateDepartures()
	{
		const GameTime now = m_now();
		std::erase_if(m_departures, [this, now](const auto& entry)
		{
			if (entry.second == 0 || now < entry.second)
			{
				return false;
			}

			m_directory.ClearReservation(entry.first);
			return true;
		});
	}

	void ShardService::PlaceAtLogin(const PlacementRequest& request, LoginCallback callback)
	{
		Assignment assignment;
		assignment.request = request;
		assignment.isLogin = true;
		assignment.callback = std::move(callback);
		Assign(std::move(assignment));
	}

	bool ShardService::PlaceInto(const uint64 characterGuid, const InstanceId shard, const LocaleIndex locale)
	{
		const std::optional<ShardDirectory::Location> info = m_directory.Locate(shard);
		if (!info || info->state == ShardState::Creating)
		{
			return false;
		}

		BeginPlacement(characterGuid);
		m_heldFor.erase(characterGuid);
		m_directory.Enter(characterGuid, shard, locale, m_now());
		ServeQueue();
		return true;
	}

	bool ShardService::OrderMove(const uint64 characterGuid, const InstanceId shard)
	{
		const std::optional<ShardDirectory::Location> target = m_directory.Locate(shard);
		const std::optional<ShardDirectory::Location> current = m_directory.Locate(m_directory.GetShardOf(characterGuid));
		if (!target || target->state == ShardState::Creating || !current || m_directory.GetShardOf(characterGuid) == shard)
		{
			return false;
		}

		CancelMove(characterGuid);
		ForgetDeparture(characterGuid);
		m_heldFor.erase(characterGuid);
		m_directory.Reserve(characterGuid, shard);
		RequestMove(characterGuid, m_moves.insert_or_assign(characterGuid, Move{ shard, MoveOrigin::Ordered, MoveKind::Now }).first->second);
		return true;
	}

	ShardService::Move* ShardService::FindMove(const uint64 characterGuid, const uint64 number)
	{
		const auto it = m_moves.find(characterGuid);
		return it != m_moves.end() && it->second.number == number ? &it->second : nullptr;
	}

	void ShardService::OnMoveFailed(const uint64 characterGuid, const uint64 number)
	{
		Move* const current = FindMove(characterGuid, number);
		if (!current)
		{
			return;
		}

		Move& move = *current;
		if (move.origin == MoveOrigin::Ordered)
		{
			m_moves.erase(characterGuid);
			m_directory.ClearReservation(characterGuid);
			ServeQueue();
			return;
		}

		const auto closing = m_closings.find(m_directory.GetShardOf(characterGuid));
		if (move.origin == MoveOrigin::Closing && closing != m_closings.end())
		{
			if (move.kind == MoveKind::WhenFree)
			{
				// The place stays. The player may try again.
				m_moves.erase(characterGuid);
				OnCharacterChanged(characterGuid);
				closingNotice(characterGuid, { ClosingNotice::Kind::SwitchFailed, *GetClosingTime(characterGuid) });
				return;
			}

			if (++closing->second.failures[characterGuid] >= MaxForcedFailures)
			{
				move.kind = MoveKind::ForcedLoadingScreen;
			}
			move.retryAt = m_now() + constants::OneSecond;
			WLOG("Character " << log_hex_digit(characterGuid) << " could not be sent out of the closed shard");
			return;
		}

		++move.failures;
		move.retryAt = m_now() + (move.failures < MaxMoveFailures ? m_limits.moveRetryTime : MovePauseTime);
		WLOG("Character " << log_hex_digit(characterGuid) << " could not be sent to shard " << move.target << " (" << move.failures << " times in a row)");
	}

	void ShardService::OnMoveGivenUp(const uint64 characterGuid, const uint64 number)
	{
		Move* const move = FindMove(characterGuid, number);
		if (!move)
		{
			return;
		}

		if (move->kind != MoveKind::WhenFree)
		{
			OnMoveFailed(characterGuid, number);
			return;
		}

		move->failures = 0;
		RequestMove(characterGuid, *move);
	}

	std::optional<NodeId> ShardService::PlaceInDungeon(const uint64 characterGuid, const MapId mapId, const InstanceId instance, const std::optional<NodeId> existingNode)
	{
		const std::optional<NodeId> node = existingNode ? existingNode : ChooseNode(m_directory.BuildNodes(mapId, characterGuid), 0);
		if (!node)
		{
			return std::nullopt;
		}

		BeginPlacement(characterGuid);
		m_heldFor.erase(characterGuid);
		m_directory.EnterDungeon(characterGuid, *node, mapId, instance, m_now());
		ServeQueue();
		return node;
	}

	void ShardService::CloseDungeon(const InstanceId& instance)
	{
		if (const std::optional<ShardDirectory::Location> dungeon = m_directory.LocateDungeon(instance))
		{
			m_link.CloseShard(dungeon->node, instance);
			m_directory.RemoveDungeon(instance);
		}
	}

	void ShardService::OnLeft(const uint64 characterGuid, const bool connectionLost)
	{
		if (connectionLost)
		{
			m_lostConnections.insert_or_assign(characterGuid, m_now());
		}

		OnJoinFailed(characterGuid);
	}

	void ShardService::OnWorkerLost(const std::vector<uint64>& characters)
	{
		for (const uint64 characterGuid : characters)
		{
			LeaveQueue(characterGuid);
			m_lostConnections.insert_or_assign(characterGuid, m_now());
			LeaveShard(characterGuid);
		}
		ServeQueue();
	}

	void ShardService::OnJoinFailed(const uint64 characterGuid)
	{
		LeaveShard(characterGuid);
		ServeQueue();
	}

	void ShardService::LeaveShard(const uint64 characterGuid)
	{
		CancelMove(characterGuid);
		BeginPlacement(characterGuid);
		m_directory.Leave(characterGuid, m_now());
	}

	void ShardService::OnEntered(const uint64 characterGuid)
	{
		if (const auto returning = m_returning.find(characterGuid); returning != m_returning.end())
		{
			// It is told once the shard is known.
			returning->second.isInWorld = 1;
			return;
		}

		m_arrived.insert(characterGuid);
		m_lostConnections.erase(characterGuid);

		// Nobody is to blame for leaving a shard that closes.
		const std::optional<ShardDirectory::Location> shard = m_directory.Locate(m_directory.GetShardOf(characterGuid));
		const bool isCounted = !shard || !m_closings.contains(m_directory.GetLastShard(characterGuid, shard->mapId));
		m_directory.ConfirmArrival(characterGuid, m_now(), isCounted);
		OnCharacterChanged(characterGuid);
	}

	void ShardService::ReconcileGroup(const uint64 groupId, const uint64 leader, const std::vector<uint64>& members)
	{
		Group& group = m_groups[groupId];
		const bool hasLostMembers = std::any_of(group.members.begin(), group.members.end(), [&members](const uint64 member)
		{
			return std::find(members.begin(), members.end(), member) == members.end();
		});
		for (const uint64 member : group.members)
		{
			if (std::find(members.begin(), members.end(), member) == members.end())
			{
				CancelGroupMove(member);
				if (const auto it = m_groupOf.find(member); it != m_groupOf.end() && it->second == groupId)
				{
					m_groupOf.erase(it);
				}
			}
		}

		group.leader = leader;
		group.members = members;
		for (const uint64 member : members)
		{
			m_groupOf[member] = groupId;
		}
		m_changedGroups.insert(groupId);
		if (m_isGathering)
		{
			return;
		}
		if (hasLostMembers)
		{
			ServeQueue();
			return;
		}

		// No place became free, so nothing changes for the other groups. There may be thousands.
		GatherGroup(groupId);
		MaintainClosings();
		ServeLogins();
	}

	void ShardService::ForgetGroup(const uint64 groupId)
	{
		const auto it = m_groups.find(groupId);
		if (it == m_groups.end())
		{
			return;
		}

		for (const uint64 member : it->second.members)
		{
			CancelGroupMove(member);
		}
		EraseGroup(groupId);
		ServeQueue();
	}

	void ShardService::CancelQueue(const uint64 characterGuid)
	{
		if (LeaveQueue(characterGuid))
		{
			ServeQueue();
		}
	}

	bool ShardService::LeaveQueue(const uint64 characterGuid)
	{
		m_queue.Leave(characterGuid);
		m_queued.erase(characterGuid);
		if (m_reservedSince.erase(characterGuid) == 0)
		{
			return false;
		}
		m_directory.ClearReservation(characterGuid);
		return true;
	}

	void ShardService::OnNodeChanged(const NodeId node, std::vector<MapId> maps, const uint32 capacity)
	{
		m_directory.SetNode(node, std::move(maps), capacity);
		OnPlaceFreed(node);
		ServeQueue();
	}

	void ShardService::OnInstanceCountChanged(const NodeId node, const uint32 instances)
	{
		m_directory.SetInstanceCount(node, instances);
	}

	void ShardService::OnNodeLost(const NodeId node)
	{
		m_retiring.erase(node);
		m_awaitedNodes.erase(node);
		std::erase_if(m_returning, [node](const auto& entry) { return entry.second.node == node; });
		std::vector<Assignment> waiting;
		const std::vector<InstanceId> lost = m_directory.RemoveNode(node);
		ForgetLostDepartures();

		// Without another host, the retiring node is needed again. This comes before anybody is assigned.
		std::vector<NodeId> needed;
		for (const auto& [id, retiring] : m_retiring)
		{
			if (m_directory.FindMapWithoutOtherHost(id))
			{
				needed.push_back(id);
			}
		}
		for (const NodeId id : needed)
		{
			WLOG("World node " << id << " does not retire: no other node hosts its maps");
			CancelRetiring(id);
		}

		for (const InstanceId& shard : lost)
		{
			EndClosing(shard);
			for (Assignment& assignment : TakeWaiting(shard))
			{
				waiting.push_back(std::move(assignment));
			}
		}

		Reassign(std::move(waiting), false);
		ServeQueue();
	}

	void ShardService::OnShardReturned(const NodeId node, const InstanceId id, const MapId mapId, const bool isDungeon)
	{
		m_directory.AddReturned(id, mapId, node, isDungeon, m_now());
	}

	void ShardService::Gather(const uint64 lastMove)
	{
		m_isGathering = true;
		m_lastMove = lastMove;
	}

	void ShardService::AddReturned(const PlaceReturned& place)
	{
		if (!TakeReturned(place))
		{
			m_returning.insert_or_assign(place.character, place);
		}
	}

	bool ShardService::TakeReturned(const PlaceReturned& place)
	{
		if (m_directory.Locate(place.instance))
		{
			m_directory.Enter(place.character, place.instance, static_cast<LocaleIndex>(place.locale), m_now());
		}
		else if (const std::optional<ShardDirectory::Location> dungeon = m_directory.LocateDungeon(place.instance))
		{
			m_directory.EnterDungeon(place.character, dungeon->node, dungeon->mapId, place.instance, m_now());
		}
		else
		{
			return false;
		}

		if (place.isInWorld != 0)
		{
			OnEntered(place.character);
		}
		placeReturned(place.character, place.isInWorld != 0);
		return true;
	}

	bool ShardService::IsWaitingForNodes() const { return m_isGathering || !m_awaitedNodes.empty(); }
	bool ShardService::IsReturning(const uint64 characterGuid) const { return m_returning.contains(characterGuid); }

	void ShardService::OnNodeReturned(const NodeId node)
	{
		m_awaitedNodes.erase(node);
		std::vector<PlaceReturned> places;
		for (const PlaceReturned& place : std::views::values(m_returning))
		{
			if (place.node == node)
			{
				places.push_back(place);
			}
		}

		for (const PlaceReturned& place : places)
		{
			m_returning.erase(place.character);
			if (!TakeReturned(place))
			{
				WLOG("Character " << log_hex_digit(place.character) << " was in instance " << place.instance << ", which world node " << node << " does not have any more");
			}
		}
	}

	void ShardService::Open(const std::vector<NodeId>& awaited)
	{
		m_isGathering = false;
		m_awaitedNodes.insert(awaited.begin(), awaited.end());
		std::erase_if(m_returning, [&awaited](const auto& entry) { return std::ranges::find(awaited, entry.second.node) == awaited.end(); });
		ServeQueue();
	}

	void ShardService::OnShardOpened(const InstanceId id)
	{
		m_directory.MarkOpen(id);
		for (const Assignment& assignment : TakeWaiting(id))
		{
			Answer(assignment, id);
		}
	}

	void ShardService::OnShardFailed(const InstanceId id)
	{
		m_directory.RemoveShard(id);
		ForgetLostDepartures();
		for (const auto& [node, retiring] : m_retiring)
		{
			if (retiring.replacements.contains(id))
			{
				WLOG("World node " << node << " does not retire: shard " << id << " could not be opened for its players");
				CancelRetiring(node);
				break;
			}
		}
		Reassign(TakeWaiting(id), true);
		ServeQueue();
	}

	void ShardService::OnShardClosed(const InstanceId id)
	{
		if (!m_directory.Locate(id))
		{
			m_directory.RemoveDungeon(id);
			return;
		}

		ILOG("Shard " << id << " is closed");
		EndClosing(id);
		m_directory.RemoveShard(id);
		ForgetLostDepartures();
		Reassign(TakeWaiting(id), false);
		ServeQueue();
	}

	bool ShardService::Drain(const InstanceId id)
	{
		if (!m_directory.SetDraining(id))
		{
			return false;
		}

		// It no longer counts towards the maximum, so another one may open.
		ServeQueue();
		return true;
	}

	void ShardService::Update()
	{
		if (m_isGathering)
		{
			return;
		}

		const GameTime now = m_now();
		UpdateRetiring();

		for (const InstanceId& id : m_directory.CollectClosable(now, m_limits))
		{
			// Draining from the order on, so that nobody is sent there until the node confirms.
			// Repeated every time in case the node refused.
			const std::optional<ShardDirectory::Location> shard = m_directory.Locate(id);
			if (shard->state != ShardState::Draining)
			{
				ILOG("Closing the empty shard " << id << " of map " << shard->mapId);
			}
			m_directory.SetDraining(id);
			m_link.CloseShard(shard->node, id);
		}

		std::erase_if(m_lostConnections, [now](const auto& entry) { return now >= entry.second + ReconnectTime; });
		if (now >= m_lastCleanup + constants::OneMinute)
		{
			m_lastCleanup = now;
			m_directory.ForgetOldChanges(now);
		}

		std::erase_if(m_reservedSince, [this, now](const auto& entry)
		{
			if (now < entry.second + ReservationTime)
			{
				return false;
			}

			m_directory.ClearReservation(entry.first);
			return true;
		});

		UpdateDepartures();
		UpdateMerging();
		m_changedGroups.insert(m_scattered.begin(), m_scattered.end());
		ServeQueue();
		UpdateClosings();

		for (auto& [characterGuid, move] : m_moves)
		{
			if (move.retryAt != 0 && now >= move.retryAt)
			{
				RequestMove(characterGuid, move);
			}
		}

		if (now >= m_lastPositionUpdate + PositionUpdateInterval)
		{
			for (const auto& [characterGuid, position] : m_queue.TakeChangedPositions())
			{
				m_lastPositionUpdate = now;
				queuePositionChanged(characterGuid, position);
			}
		}
	}

	String DescribeRefusal(const ClosingRefusal& refusal)
	{
		switch (refusal.reason)
		{
		case ClosingRefusal::Reason::UnknownShard:
			return "There is no such shard";
		case ClosingRefusal::Reason::NotOpen:
			return "The shard is still being created";
		case ClosingRefusal::Reason::AlreadyClosing:
			return "A shard of this map is closing already";
		case ClosingRefusal::Reason::LastShard:
			return "It is the last open shard of its map";
		case ClosingRefusal::Reason::NoRoom:
			return std::to_string(refusal.missingPlaces) + " places are missing in the other shards";
		}
		return {};
	}

	std::optional<ClosingRefusal> ShardService::CloseShard(const InstanceId id, const GameTime countdown)
	{
		if (m_isGathering)
		{
			return ClosingRefusal{ ClosingRefusal::Reason::UnknownShard };
		}

		using Reason = ClosingRefusal::Reason;

		const std::optional<ShardDirectory::Location> shard = m_directory.Locate(id);
		if (!shard)
		{
			return ClosingRefusal{ Reason::UnknownShard };
		}
		if (shard->state == ShardState::Creating)
		{
			return ClosingRefusal{ Reason::NotOpen };
		}

		bool hasTarget = false;
		for (const ShardInfo& other : m_directory.List())
		{
			if (other.mapId != shard->mapId)
			{
				continue;
			}
			if (m_closings.contains(other.id))
			{
				return ClosingRefusal{ Reason::AlreadyClosing };
			}
			hasTarget = hasTarget || (other.id != id && other.state == ShardState::Open && !m_directory.IsRetiring(other.node));
		}
		if (!hasTarget)
		{
			return ClosingRefusal{ Reason::LastShard };
		}

		const ClosingPlan plan = PlanPlaces({ id }, { m_limits.softLimit });
		if (plan.missingPlaces > 0)
		{
			return ClosingRefusal{ Reason::NoRoom, plan.missingPlaces };
		}

		BeginClosing(id, plan, countdown);
		return std::nullopt;
	}

	bool ShardService::SwitchNow(const uint64 characterGuid)
	{
		const InstanceId shard = m_directory.GetShardOf(characterGuid);
		const auto closing = m_closings.find(shard);
		if (closing == m_closings.end() || !m_arrived.contains(characterGuid) || m_moves.contains(characterGuid) ||
			m_departures.contains(characterGuid))
		{
			return false;
		}

		MaintainClosings();
		const InstanceId target = m_directory.GetReservation(characterGuid);
		if (!m_closings.contains(shard) || target.is_nil())
		{
			return false;
		}

		ILOG("Character " << log_hex_digit(characterGuid) << " leaves the closing shard " << shard << " for " << target);
		closing->second.asked.insert(characterGuid);
		Move move{ target, MoveOrigin::Closing };
		RequestMove(characterGuid, m_moves.insert_or_assign(characterGuid, move).first->second);

		std::vector<uint64> asked;
		if (const Group* const group = FindGroupOf(characterGuid))
		{
			for (const uint64 member : group->members)
			{
				if (m_directory.GetShardOf(member) == shard && m_arrived.contains(member) && !m_moves.contains(member) &&
					closing->second.asked.insert(member).second)
				{
					asked.push_back(member);
				}
			}
		}
		for (const uint64 member : asked)
		{
			closingNotice(member, { ClosingNotice::Kind::GroupSwitches, GetClosingTime(member).value_or(0), characterGuid });
		}
		return true;
	}

	std::optional<GameTime> ShardService::GetClosingTime(const uint64 characterGuid) const
	{
		return GetShardClosingTime(m_directory.GetShardOf(characterGuid));
	}

	std::optional<GameTime> ShardService::GetShardClosingTime(const InstanceId id) const
	{
		const auto it = m_closings.find(id);
		if (it == m_closings.end())
		{
			return std::nullopt;
		}

		const GameTime now = m_now();
		return it->second.endsAt > now ? it->second.endsAt - now : 0;
	}

	InstanceId ShardService::GetFutureShard(const uint64 characterGuid) const
	{
		const InstanceId shard = m_directory.GetShardOf(characterGuid);
		return m_closings.contains(shard) ? m_directory.GetReservation(characterGuid) : shard;
	}

	std::map<uint64, InstanceId> ShardService::GetFutureShards(const std::vector<uint64>& members, const MapId mapId) const
	{
		std::map<uint64, InstanceId> shards;
		for (const uint64 member : members)
		{
			const InstanceId shardId = GetFutureShard(member);
			if (const std::optional<ShardDirectory::Location> shard = m_directory.Locate(shardId); shard && shard->mapId == mapId)
			{
				shards.emplace(member, shardId);
			}
		}
		return shards;
	}

	ClosingPlan ShardService::PlanPlaces(const std::set<InstanceId>& ids, const PlaceOptions& options) const
	{
		return PlanPlaces(ids, options, GatherParties(ids));
	}

	ClosingPlan ShardService::PlanPlaces(const std::set<InstanceId>& ids, const PlaceOptions& options, const std::vector<ClosingParty>& parties) const
	{
		const ShardDirectory::Location shard = *m_directory.Locate(*ids.begin());
		const bool hasLimits = m_limits.maxShardsPerMap > 1;

		ClosingInput input;
		input.limit = hasLimits ? options.limit : std::numeric_limits<uint32>::max() / 2;
		input.targets = options.additional;
		for (const ShardInfo& other : m_directory.List())
		{
			const bool isUsable = other.state == ShardState::Open || (options.useCreating && other.state == ShardState::Creating);
			if (other.mapId == shard.mapId && !ids.contains(other.id) && isUsable && !m_directory.IsRetiring(other.node))
			{
				input.targets.push_back({ other.id, other.node, other.players });
			}
		}
		if (hasLimits)
		{
			for (const NodeView& node : m_directory.BuildNodes(shard.mapId, 0))
			{
				// Whoever stays on the node needs no further place on it.
				if (node.id != shard.node)
				{
					const auto taken = options.taken.find(node.id);
					const uint32 players = node.players + (taken != options.taken.end() ? taken->second : 0);
					input.nodeRoom[node.id] = node.capacity > players ? node.capacity - players : 0;
				}
			}
		}
		return PlanClosing(input, parties);
	}

	std::vector<ClosingParty> ShardService::GatherParties(const std::set<InstanceId>& ids) const
	{
		const MapId mapId = m_directory.Locate(*ids.begin())->mapId;
		std::vector<ClosingParty> parties;
		std::set<uint64> characters;
		for (const InstanceId& id : ids)
		{
			for (const uint64 guid : m_directory.GetPlayersIn(id))
			{
				// Whoever is on the way out has a place already.
				const auto move = m_moves.find(guid);
				const bool isLeaving = (move != m_moves.end() && !ids.contains(move->second.target)) ||
					(m_departures.contains(guid) && !ids.contains(m_directory.GetReservation(guid)));
				if (!isLeaving)
				{
					characters.insert(guid);
				}
			}
			for (const uint64 guid : m_directory.GetReservedIn(id))
			{
				// Whoever is on the way in stays where it is.
				if (!m_moves.contains(guid))
				{
					characters.insert(guid);
				}
			}
		}

		const auto addParty = [&](ClosingParty party)
		{
			for (const uint64 member : party.members)
			{
				std::vector<ShardView> views = m_directory.BuildInput(member, mapId, m_directory.GetLocaleOf(member), m_limits, m_relation).shards;
				if (party.views.empty())
				{
					party.views = std::move(views);
					continue;
				}

				// Everybody sees the same shards in the same order.
				for (size_t i = 0; i < views.size(); ++i)
				{
					party.views[i].friends += views[i].friends;
					party.views[i].guildMates += views[i].guildMates;
					party.views[i].sameLanguage += views[i].sameLanguage;
				}
			}
			parties.push_back(std::move(party));
		};

		std::set<uint64> groups;
		for (const uint64 guid : characters)
		{
			if (const auto it = m_groupOf.find(guid); it != m_groupOf.end())
			{
				groups.insert(it->second);
			}
		}
		for (const uint64 groupId : groups)
		{
			const Group& group = m_groups.at(groupId);
			ClosingParty party;
			std::vector<uint64> others;
			for (const uint64 member : group.members)
			{
				if (characters.erase(member) > 0)
				{
					party.members.push_back(member);
				}
				else if (!ids.contains(m_directory.GetShardOf(member)))
				{
					others.push_back(member);
				}
			}
			if (!party.members.empty())
			{
				party.preferred = FindGroupShard(group.leader, GetFutureShards(others, mapId));
				addParty(std::move(party));
			}
		}
		for (const uint64 guid : characters)
		{
			addParty({ { guid } });
		}
		return parties;
	}

	void ShardService::BeginClosing(const InstanceId id, const ClosingPlan& plan, const GameTime countdown)
	{
		ILOG("Shard " << id << " closes in " << countdown / constants::OneSecond << " seconds, " << plan.targets.size() << " places are held elsewhere");
		m_directory.SetDraining(id);
		m_closings[id].endsAt = m_now() + countdown;

		for (const uint64 guid : m_directory.GetReservedIn(id))
		{
			CancelMove(guid);
		}
		for (const auto& [guid, target] : plan.targets)
		{
			// Whoever comes from the queue simply logs in somewhere else.
			m_directory.Reserve(guid, target);
			if (m_directory.GetShardOf(guid) == id)
			{
				m_heldFor[guid] = id;
			}
		}
		ServeQueue();

		for (const uint64 guid : m_directory.GetPlayersIn(id))
		{
			if (m_arrived.contains(guid))
			{
				closingNotice(guid, { ClosingNotice::Kind::Countdown, countdown });
			}
		}
	}

	String DescribeRefusal(const RetireRefusal& refusal)
	{
		switch (refusal.reason)
		{
		case RetireRefusal::Reason::UnknownNode:
			return "There is no such node";
		case RetireRefusal::Reason::AlreadyRetiring:
			return "The node is retiring already";
		case RetireRefusal::Reason::NoOtherHost:
			return "No other node hosts map " + std::to_string(refusal.mapId);
		case RetireRefusal::Reason::NoRoom:
			return std::to_string(refusal.missingPlaces) + " places are missing on the other nodes";
		}
		return {};
	}

	std::variant<RetirePlan, RetireRefusal> ShardService::RetireNode(const NodeId node, const GameTime countdown)
	{
		if (m_isGathering)
		{
			return RetireRefusal{ RetireRefusal::Reason::UnknownNode };
		}

		using Reason = RetireRefusal::Reason;

		const std::vector<NodeInfo> nodes = m_directory.ListNodes();
		if (std::none_of(nodes.begin(), nodes.end(), [node](const NodeInfo& info) { return info.id == node; }))
		{
			return RetireRefusal{ Reason::UnknownNode };
		}
		if (m_retiring.contains(node))
		{
			return RetireRefusal{ Reason::AlreadyRetiring };
		}
		if (const std::optional<MapId> mapId = m_directory.FindMapWithoutOtherHost(node))
		{
			return RetireRefusal{ Reason::NoOtherHost, *mapId };
		}

		m_directory.SetRetiring(node, true);
		const RetireStep step = PlanRetiring(node);
		if (step.missingPlaces > 0)
		{
			m_directory.SetRetiring(node, false);
			return RetireRefusal{ Reason::NoRoom, 0, step.missingPlaces };
		}

		ILOG("World node " << node << " retires: " << step.players << " players leave, " << step.newShards.size() << " shards open for them");
		m_retiring[node].countdown = countdown;
		ApplyRetiring(node, step);
		return RetirePlan{ step.players, static_cast<uint32>(step.newShards.size()) };
	}

	bool ShardService::CancelRetiring(const NodeId node)
	{
		const auto it = m_retiring.find(node);
		if (it == m_retiring.end() || it->second.isReported)
		{
			return false;
		}

		ILOG("World node " << node << " stays in the pool");
		for (const InstanceId& id : it->second.replacements)
		{
			m_directory.SetDraining(id);
		}
		m_retiring.erase(it);
		m_directory.SetRetiring(node, false);
		return true;
	}

	ShardService::RetireStep ShardService::PlanRetiring(const NodeId node) const
	{
		const bool hasLimits = m_limits.maxShardsPerMap > 1;
		std::map<MapId, std::set<InstanceId>> leaving;
		std::map<MapId, uint32> staying;
		for (const ShardInfo& shard : m_directory.List())
		{
			if (shard.node == node && !m_closings.contains(shard.id))
			{
				leaving[shard.mapId].insert(shard.id);
			}
			else if (shard.state != ShardState::Draining && !m_directory.IsRetiring(shard.node))
			{
				++staying[shard.mapId];
			}
		}

		RetireStep step;
		PlaceOptions options{ m_limits.softLimit, true };
		for (const auto& [mapId, ids] : leaving)
		{
			options.additional.clear();

			// The same for every attempt, and by far the longest part of it.
			const std::vector<ClosingParty> parties = GatherParties(ids);
			ClosingPlan plan = PlanPlaces(ids, options, parties);
			while (plan.missingPlaces > 0)
			{
				std::vector<NodeView> nodes = m_directory.BuildNodes(mapId, 0);
				for (NodeView& view : nodes)
				{
					const auto taken = options.taken.find(view.id);
					view.players += taken != options.taken.end() ? taken->second : 0;
					const auto added = std::count_if(options.additional.begin(), options.additional.end(), [&view](const ClosingTarget& target) { return target.node == view.id; });
					view.instances += static_cast<uint32>(added);
					view.hasShardOfMap = view.hasShardOfMap || added > 0;
				}

				const std::optional<NodeId> host = ChooseNode(nodes, hasLimits ? 1 : 0);
				if (!host || staying[mapId] + options.additional.size() >= m_limits.maxShardsPerMap)
				{
					step.missingPlaces += plan.missingPlaces;
					break;
				}
				options.additional.push_back({ GenerateInstanceId(), *host, 0 });
				plan = PlanPlaces(ids, options, parties);
			}

			step.players += static_cast<uint32>(plan.targets.size());
			for (const ClosingTarget& target : options.additional)
			{
				step.newShards.emplace_back(mapId, target.node);
			}
			for (const auto& [guid, target] : plan.targets)
			{
				const auto added = std::find_if(options.additional.begin(), options.additional.end(), [&target](const ClosingTarget& entry) { return entry.id == target; });
				++options.taken[added != options.additional.end() ? added->node : m_directory.Locate(target)->node];
			}

			// Everybody belongs to the shard it is in or has a place held in.
			for (const InstanceId& id : ids)
			{
				ClosingPlan& own = step.closings[id];
				for (const std::vector<uint64>& characters : { m_directory.GetPlayersIn(id), m_directory.GetReservedIn(id) })
				{
					for (const uint64 guid : characters)
					{
						if (const auto it = plan.targets.find(guid); it != plan.targets.end())
						{
							own.targets.insert(*it);
						}
					}
				}
			}
		}
		return step;
	}

	void ShardService::ApplyRetiring(const NodeId node, const RetireStep& step)
	{
		Retiring& retiring = m_retiring.at(node);
		for (const auto& [mapId, host] : step.newShards)
		{
			const InstanceId shard = m_directory.AddShard(mapId, host, m_now());
			retiring.replacements.insert(shard);
			OrderShard(host, shard, mapId);
		}
		if (!step.newShards.empty())
		{
			return;
		}

		// Nobody is told before there is a place for everybody.
		std::set<MapId> maps;
		for (const auto& [id, plan] : step.closings)
		{
			maps.insert(m_directory.Locate(id)->mapId);
		}
		for (const ShardInfo& shard : m_directory.List())
		{
			if (shard.state == ShardState::Creating && (maps.contains(shard.mapId) || retiring.replacements.contains(shard.id)))
			{
				return;
			}
		}

		const GameTime countdown = retiring.countdown;
		retiring.replacements.clear();
		for (const auto& [id, plan] : step.closings)
		{
			BeginClosing(id, plan, countdown);
		}
	}

	void ShardService::UpdateRetiring()
	{
		std::vector<NodeId> nodes;
		for (const auto& [id, retiring] : m_retiring)
		{
			nodes.push_back(id);
		}

		for (const NodeId node : nodes)
		{
			const std::optional<MapId> mapId = m_directory.FindMapWithoutOtherHost(node);
			const RetireStep step = mapId ? RetireStep{} : PlanRetiring(node);
			if (mapId || step.missingPlaces > 0)
			{
				WLOG("World node " << node << " does not retire: there is no room for its players any more");
				CancelRetiring(node);
				continue;
			}
			ApplyRetiring(node, step);

			const std::vector<NodeInfo> infos = m_directory.ListNodes();
			const auto info = std::find_if(infos.begin(), infos.end(), [node](const NodeInfo& entry) { return entry.id == node; });
			if (info->players == 0 && info->shards == 0 && info->instances == 0 && !std::exchange(m_retiring.at(node).isReported, true))
			{
				ILOG("The retiring world node " << node << " is empty");
				nodeEmpty(node);
			}
		}
	}

	void ShardService::MaintainClosings()
	{
		if (m_closings.empty())
		{
			return;
		}

		std::vector<InstanceId> closings;
		for (const auto& [id, closing] : m_closings)
		{
			closings.push_back(id);
		}

		std::vector<uint64> failed;
		for (const InstanceId& id : closings)
		{
			for (const uint64 guid : m_directory.GetPlayersIn(id))
			{
				const auto move = m_moves.find(guid);
				const std::optional<ShardDirectory::Location> target = m_directory.Locate(m_directory.GetReservation(guid));
				if (target && target->state != ShardState::Draining)
				{
					continue;
				}

				// An order of a game master or the way to the group has lost its target.
				if (move != m_moves.end())
				{
					if (move->second.origin == MoveOrigin::Closing && move->second.kind == MoveKind::WhenFree)
					{
						failed.push_back(guid);
					}
					CancelMove(guid);
				}

				const InstanceId place = FindClosingTarget(guid, id);
				if (place.is_nil())
				{
					Reopen(id);
					break;
				}
				ForgetDeparture(guid);
				m_directory.Reserve(guid, place);
				m_heldFor[guid] = id;
			}
		}

		for (const uint64 guid : failed)
		{
			if (const std::optional<GameTime> remaining = GetClosingTime(guid))
			{
				closingNotice(guid, { ClosingNotice::Kind::SwitchFailed, *remaining });
			}
		}
	}

	InstanceId ShardService::FindClosingTarget(const uint64 characterGuid, const InstanceId closing)
	{
		const auto [mapId, node, state] = *m_directory.Locate(closing);
		AssignmentInput input = m_directory.BuildInput(characterGuid, mapId, m_directory.GetLocaleOf(characterGuid), m_limits, m_relation);
		input.lastShard = InstanceId{};
		if (const Group* const group = FindGroupOf(characterGuid))
		{
			input.groupShard = FindGroupShard(group->leader, GetFutureShards(group->members, mapId));
		}
		std::erase_if(input.shards, [](const ShardView& shard) { return shard.state == ShardState::Draining; });

		// Instead of opening a new shard on the same node, the old one can stay.
		std::erase_if(input.nodes, [node](const NodeView& view) { return view.id == node; });

		const InGamePlan plan = PlanInGame(input);
		if (const auto* join = std::get_if<JoinShard>(&plan))
		{
			return join->id;
		}
		if (const auto* open = std::get_if<OpenShard>(&plan))
		{
			const InstanceId shard = m_directory.AddShard(mapId, open->node, m_now());
			OrderShard(open->node, shard, mapId);
			return shard;
		}
		return InstanceId{};
	}

	void ShardService::Reopen(const InstanceId id)
	{
		WLOG("Shard " << id << " stays open: there is no other place for its players");
		std::vector<uint64> players;
		for (const uint64 guid : m_directory.GetPlayersIn(id))
		{
			if (const auto move = m_moves.find(guid); move != m_moves.end() && move->second.origin == MoveOrigin::Closing)
			{
				CancelMove(guid);
			}
			if (m_arrived.contains(guid))
			{
				players.push_back(guid);
			}
		}

		const auto closing = m_closings.find(id);
		const bool hasEnded = closing != m_closings.end() && closing->second.hasEnded;
		EndClosing(id);
		m_directory.Reopen(id);
		if (hasEnded)
		{
			m_link.ResumeShard(m_directory.Locate(id)->node, id);
		}
		for (const uint64 guid : players)
		{
			closingNotice(guid, { ClosingNotice::Kind::Reopened });
		}
	}

	void ShardService::EndClosing(const InstanceId id)
	{
		if (m_closings.erase(id) == 0)
		{
			return;
		}

		std::erase_if(m_heldFor, [this, &id](const auto& entry)
		{
			if (entry.second != id)
			{
				return false;
			}
			m_directory.ClearReservation(entry.first);
			return true;
		});
	}

	void ShardService::UpdateClosings()
	{
		const GameTime now = m_now();
		for (auto& [id, closing] : m_closings)
		{
			if (now < closing.endsAt)
			{
				continue;
			}

			const NodeId node = m_directory.Locate(id)->node;
			if (!std::exchange(closing.hasEnded, true))
			{
				ILOG("The time of shard " << id << " is up");
				m_link.EndShard(node, id);
			}

			std::map<InstanceId, uint32> sent;
			for (const uint64 guid : m_directory.GetPlayersIn(id))
			{
				const InstanceId target = m_directory.GetReservation(guid);
				const auto move = m_moves.find(guid);
				if (!m_arrived.contains(guid) || target.is_nil() || m_departures.contains(guid) || (move != m_moves.end() && move->second.kind != MoveKind::WhenFree) ||
					sent[target] >= ForcedMovesPerSecond)
				{
					continue;
				}

				++sent[target];
				RequestMove(guid, m_moves.insert_or_assign(guid, Move{ target, MoveOrigin::Closing, MoveKind::Forced }).first->second);
			}

			if (now >= closing.endsAt + ClosingPatience)
			{
				m_link.ForceCloseShard(node, id);
			}
		}
	}

	void ShardService::UpdateMerging()
	{
		if (!m_limits.autoMerge || m_limits.maxShardsPerMap <= 1 || m_isMergingPaused)
		{
			m_mergeableSince.clear();
			return;
		}

		std::map<MapId, std::vector<ShardInfo>> maps;
		for (ShardInfo& shard : m_directory.List())
		{
			maps[shard.mapId].push_back(std::move(shard));
		}
		std::erase_if(m_mergeableSince, [&maps](const auto& entry) { return !maps.contains(entry.first); });

		const GameTime now = m_now();
		const uint32 limit = m_limits.softLimit * MergeFillPercent / 100;
		for (const auto& [mapId, shards] : maps)
		{
			const auto isSettled = [this](const ShardInfo& shard)
			{
				return shard.state == ShardState::Open && std::none_of(m_reservedSince.begin(), m_reservedSince.end(), [this, &shard](const auto& entry)
				{
					return m_directory.GetReservation(entry.first) == shard.id;
				});
			};
			if (shards.size() < 2 || m_queue.GetLength(mapId) > 0 || !std::all_of(shards.begin(), shards.end(), isSettled))
			{
				m_mergeableSince.erase(mapId);
				continue;
			}

			// On a tie the one whose node has more to do.
			const std::vector<NodeView> nodes = m_directory.BuildNodes(mapId, 0);
			const auto getNodePlayers = [&nodes](const NodeId id)
			{
				const auto it = std::find_if(nodes.begin(), nodes.end(), [id](const NodeView& node) { return node.id == id; });
				return it != nodes.end() ? it->players : 0;
			};
			const auto smallest = std::min_element(shards.begin(), shards.end(), [&](const ShardInfo& a, const ShardInfo& b)
			{
				return a.players != b.players ? a.players < b.players : getNodePlayers(a.node) > getNodePlayers(b.node);
			});

			// Cheap and enough to watch the time. The plan with groups and nodes follows at the end.
			uint32 room = 0;
			for (const ShardInfo& shard : shards)
			{
				room += shard.id != smallest->id && shard.players < limit ? limit - shard.players : 0;
			}
			if (smallest->players == 0 || smallest->players > room)
			{
				m_mergeableSince.erase(mapId);
				continue;
			}

			const GameTime since = m_mergeableSince.try_emplace(mapId, now).first->second;
			if (now < since + m_limits.mergeAfter)
			{
				continue;
			}

			m_mergeableSince.erase(mapId);
			if (const ClosingPlan plan = PlanPlaces({ smallest->id }, { limit }); plan.missingPlaces == 0)
			{
				ILOG("The players of map " << mapId << " fit into fewer shards");
				BeginClosing(smallest->id, plan, m_limits.closeCountdown);
			}
		}
	}

	std::map<MapId, uint32> ShardService::GetQueues() const
	{
		std::map<MapId, uint32> queues;
		for (const MapId mapId : m_queue.GetMaps())
		{
			queues.emplace(mapId, m_queue.GetLength(mapId));
		}
		return queues;
	}

	ShardService::GroupInfo ShardService::GetGroupInfo(const PlacementRequest& request) const
	{
		std::map<uint64, InstanceId> memberShards;
		for (const uint64 member : request.groupMembers)
		{
			if (member == request.characterGuid)
			{
				continue;
			}

			// Shortly before a shard closes, the group is met where it is going.
			InstanceId shardId = m_directory.GetShardOf(member);
			if (const std::optional<GameTime> remaining = GetShardClosingTime(shardId); remaining && *remaining <= ClosingEntryLimit)
			{
				shardId = GetFutureShard(member);
			}
			if (const std::optional<ShardDirectory::Location> shard = m_directory.Locate(shardId); shard && shard->mapId == request.mapId)
			{
				memberShards.emplace(member, shardId);
			}
		}

		GroupInfo group;
		group.shard = FindGroupShard(request.groupLeader, memberShards);
		group.isPaused = m_directory.IsGroupRulePaused(request.characterGuid, request.mapId, m_now());
		return group;
	}

	AssignmentInput ShardService::BuildInput(const PlacementRequest& request, const GroupInfo& group) const
	{
		AssignmentInput input = m_directory.BuildInput(request.characterGuid, request.mapId, request.locale, m_limits, m_relation);
		if (!group.isPaused)
		{
			input.groupShard = group.shard;
		}

		return input;
	}

	void ShardService::Assign(Assignment assignment)
	{
		if (assignment.isHold)
		{
			Hold(std::move(assignment));
			return;
		}

		const PlacementRequest& request = assignment.request;

		// Whoever was sent somewhere goes there, and whoever left its map for a held place gets it. A place in
		// another shard than the closing one is used, unless the group is still inside.
		const bool isMoving = m_moves.contains(request.characterGuid);
		const bool isDeparting = m_departures.contains(request.characterGuid);
		const bool hasHeldPlace = m_heldFor.contains(request.characterGuid);
		const InstanceId held = m_directory.GetReservation(request.characterGuid);
		BeginPlacement(request.characterGuid);

		const GroupInfo group = GetGroupInfo(request);
		if (const std::optional<ShardDirectory::Location> place = m_directory.Locate(held);
			place && place->mapId == request.mapId && place->state != ShardState::Draining &&
			(isMoving || isDeparting || (hasHeldPlace && !m_closings.contains(group.shard))))
		{
			Admit(std::move(assignment), held, isMoving ? "move" : isDeparting ? "held" : "closing");
			return;
		}

		const AssignmentInput input = BuildInput(request, group);
		LoginPlan plan = NoNode{};

		if (assignment.isLogin)
		{
			if (const InstanceId reserved = TakeReservedShard(request); !reserved.is_nil())
			{
				Admit(std::move(assignment), reserved, "queue");
				return;
			}

			const auto lost = m_lostConnections.find(request.characterGuid);
			const bool skipsQueue = request.isGameMaster || (lost != m_lostConnections.end() && m_now() < lost->second + ReconnectTime);
			if (!skipsQueue)
			{
				// Nobody overtakes those who wait already.
				plan = m_queue.GetLength(request.mapId) > 0 ? LoginPlan(WorldFull{}) : PlanLogin(input);
				if (std::holds_alternative<WorldFull>(plan))
				{
					const uint32 position = m_queue.Join(request.characterGuid, request.mapId);
					m_queued.insert_or_assign(request.characterGuid, request);
					ILOG("Character " << log_hex_digit(request.characterGuid) << " waits for a place on map " << request.mapId << " at position " << position);
					assignment.callback(Queued{ position });
					return;
				}
			}
			else
			{
				std::visit([&plan](const auto& result) { plan = result; }, PlanInGame(input));
			}
		}
		else
		{
			std::visit([&plan](const auto& result) { plan = result; }, PlanInGame(input));
		}

		if (const auto* join = std::get_if<JoinShard>(&plan))
		{
			Admit(std::move(assignment), join->id, GetAssignmentRuleName(join->rule));
		}
		else if (const auto* open = std::get_if<OpenShard>(&plan))
		{
			const InstanceId shard = m_directory.AddShard(request.mapId, open->node, m_now());
			const MapId mapId = request.mapId;
			Admit(std::move(assignment), shard, GetAssignmentRuleName(open->rule));
			OrderShard(open->node, shard, mapId);
		}
		else
		{
			WLOG("No world node hosts map " << request.mapId << " for character " << log_hex_digit(request.characterGuid));
			m_directory.Leave(request.characterGuid, m_now());
			assignment.callback(NoNode{});
		}
	}

	InstanceId ShardService::TakeReservedShard(const PlacementRequest& request)
	{
		if (m_reservedSince.erase(request.characterGuid) == 0)
		{
			return InstanceId{};
		}

		const InstanceId reserved = m_directory.GetReservation(request.characterGuid);
		m_directory.ClearReservation(request.characterGuid);

		const std::optional<ShardDirectory::Location> shard = m_directory.Locate(reserved);
		return shard && shard->mapId == request.mapId ? reserved : InstanceId{};
	}

	void ShardService::OrderShard(const NodeId node, const InstanceId shard, const MapId mapId)
	{
		ILOG("Ordering shard " << shard << " of map " << mapId << " on world node " << node);
		m_link.RequestShard(node, shard, mapId);
	}

	void ShardService::Admit(Assignment assignment, const InstanceId shard, const char* rule)
	{
		const PlacementRequest& request = assignment.request;
		ILOG("Character " << log_hex_digit(request.characterGuid) << " goes to shard " << shard << " of map " << request.mapId << " (rule: " << rule << ")");

		m_queue.Leave(request.characterGuid);
		m_queued.erase(request.characterGuid);
		m_heldFor.erase(request.characterGuid);
		m_directory.Enter(request.characterGuid, shard, request.locale, m_now());

		if (m_directory.Locate(shard)->state == ShardState::Creating)
		{
			m_waiting[shard].push_back(std::move(assignment));
			return;
		}

		Answer(assignment, shard);
	}

	void ShardService::Answer(const Assignment& assignment, const InstanceId shard)
	{
		if (assignment.isHold)
		{
			m_departures[assignment.request.characterGuid] = m_now() + HeldPlaceTime;
		}

		const GroupInfo group = GetGroupInfo(assignment.request);
		const PlacementRequest& request = assignment.request;
		const bool isApart = !group.shard.is_nil() && group.shard != shard &&
			FindGroupShard(request.groupLeader, GetFutureShards(request.groupMembers, request.mapId)) != shard;

		Placement placement;
		placement.node = m_directory.Locate(shard)->node;
		placement.shard = shard;
		placement.groupRulePaused = isApart && group.isPaused;
		placement.groupShardFull = isApart && !group.isPaused;
		assignment.callback(placement);
	}

	void ShardService::Reassign(std::vector<Assignment> assignments, const bool shardFailed)
	{
		for (Assignment& assignment : assignments)
		{
			if (shardFailed && ++assignment.failures > 1)
			{
				assignment.callback(NoNode{});
				continue;
			}

			Assign(std::move(assignment));
		}
	}

	std::vector<ShardService::Assignment> ShardService::TakeWaiting(const InstanceId shard)
	{
		std::vector<Assignment> waiting;
		if (const auto it = m_waiting.find(shard); it != m_waiting.end())
		{
			waiting = std::move(it->second);
			m_waiting.erase(it);
		}
		return waiting;
	}

	void ShardService::DropWaiting(const uint64 characterGuid)
	{
		for (auto& [shard, assignments] : m_waiting)
		{
			std::erase_if(assignments, [characterGuid](const Assignment& assignment)
			{
				return assignment.request.characterGuid == characterGuid;
			});
		}
	}

	void ShardService::BeginPlacement(const uint64 characterGuid)
	{
		DropWaiting(characterGuid);
		m_arrived.erase(characterGuid);

		// Wherever the character goes now, it left the node that was asked to send it. A place held
		// because its shard closes stays.
		m_returning.erase(characterGuid);
		const bool wasMoving = m_moves.erase(characterGuid) > 0;
		const bool wasDeparting = m_departures.erase(characterGuid) > 0;
		if ((wasMoving || wasDeparting) && !m_heldFor.contains(characterGuid))
		{
			m_directory.ClearReservation(characterGuid);
		}
	}

	void ShardService::CancelMove(const uint64 characterGuid)
	{
		const auto it = m_moves.find(characterGuid);
		if (it == m_moves.end())
		{
			return;
		}

		const uint64 number = it->second.number;
		m_moves.erase(it);
		OnCharacterChanged(characterGuid);
		if (!m_heldFor.contains(characterGuid))
		{
			m_directory.ClearReservation(characterGuid);
		}
		m_mover.CancelMove(characterGuid, number);
	}

	void ShardService::CancelGroupMove(const uint64 characterGuid)
	{
		if (const auto it = m_moves.find(characterGuid); it != m_moves.end() && it->second.origin == MoveOrigin::Group)
		{
			CancelMove(characterGuid);
		}
	}

	void ShardService::RequestMove(const uint64 characterGuid, Move& move)
	{
		// Whoever closes the target shard cancels the moves to it first.
		move.retryAt = 0;
		if (const std::optional<ShardDirectory::Location> target = m_directory.Locate(move.target))
		{
			if (target->state == ShardState::Creating)
			{
				move.retryAt = m_now() + constants::OneSecond;
				return;
			}
			move.number = ++m_lastMove;
			m_mover.RequestMove(characterGuid, move.number, move.target, target->node, move.kind);
		}
	}

	void ShardService::OnCharacterChanged(const uint64 characterGuid)
	{
		if (const auto it = m_groupOf.find(characterGuid); it != m_groupOf.end())
		{
			m_changedGroups.insert(it->second);
		}
	}

	void ShardService::OnPlaceFreed(const NodeId node)
	{
		if (const auto it = m_groupsWaitingFor.find(node); it != m_groupsWaitingFor.end())
		{
			m_changedGroups.merge(it->second);
			m_groupsWaitingFor.erase(it);
		}
	}

	const ShardService::Group* ShardService::FindGroupOf(const uint64 characterGuid) const
	{
		const auto it = m_groupOf.find(characterGuid);
		return it != m_groupOf.end() ? &m_groups.at(it->second) : nullptr;
	}

	void ShardService::EraseGroup(const uint64 groupId)
	{
		const auto it = m_groups.find(groupId);
		for (const uint64 member : it->second.members)
		{
			if (const auto entry = m_groupOf.find(member); entry != m_groupOf.end() && entry->second == groupId)
			{
				m_groupOf.erase(entry);
			}
		}
		m_scattered.erase(groupId);
		m_groups.erase(it);
	}

	InstanceId ShardService::FindMoveTarget(const uint64 groupId, const uint64 characterGuid)
	{
		const Group& group = m_groups.at(groupId);
		const InstanceId currentId = m_directory.GetShardOf(characterGuid);
		const std::optional<ShardDirectory::Location> current = m_directory.Locate(currentId);
		if (!current || m_closings.contains(currentId))
		{
			return InstanceId{};
		}

		const InstanceId target = FindGroupShard(group.leader, GetFutureShards(group.members, current->mapId));
		if (target == currentId)
		{
			return InstanceId{};
		}

		m_scattered.insert(groupId);
		if (!m_arrived.contains(characterGuid) || m_departures.contains(characterGuid) || m_directory.Locate(target)->state != ShardState::Open ||
			m_directory.IsGroupRulePaused(characterGuid, current->mapId, m_now()))
		{
			return InstanceId{};
		}

		return TryRoomForGroup(groupId, characterGuid, target) ? target : InstanceId{};
	}

	bool ShardService::TryRoomForGroup(const uint64 groupId, const uint64 characterGuid, const InstanceId target)
	{
		// The same rule the character meets when it asks for a place there.
		if (HasRoomForGroup(*m_directory.GetRoom(target, characterGuid), m_limits))
		{
			return true;
		}

		m_groupsWaitingFor[m_directory.Locate(target)->node].insert(groupId);
		return false;
	}

	void ShardService::FollowGroupInClosing(const uint64 groupId, const uint64 characterGuid)
	{
		const InstanceId shard = m_directory.GetShardOf(characterGuid);
		if (!m_closings.contains(shard))
		{
			return;
		}

		m_scattered.insert(groupId);
		if (m_moves.contains(characterGuid) || !m_heldFor.contains(characterGuid))
		{
			return;
		}

		const Group& group = m_groups.at(groupId);
		const InstanceId target = FindGroupShard(group.leader, GetFutureShards(group.members, m_directory.Locate(shard)->mapId));
		const std::optional<ShardDirectory::Location> location = m_directory.Locate(target);
		if (location && location->state == ShardState::Open && target != m_directory.GetReservation(characterGuid) &&
			TryRoomForGroup(groupId, characterGuid, target))
		{
			m_directory.Reserve(characterGuid, target);
		}
	}

	void ShardService::GatherGroups()
	{
		// In the order of the groups. What a group changes for the ones after it counts at once, for the others the next time.
		for (auto it = m_changedGroups.begin(); it != m_changedGroups.end();)
		{
			const uint64 groupId = *it;
			if (m_groups.contains(groupId))
			{
				GatherGroup(groupId);
			}
			else
			{
				m_changedGroups.erase(it);
			}
			it = m_changedGroups.upper_bound(groupId);
		}
	}

	void ShardService::GatherGroup(const uint64 groupId)
	{
		m_changedGroups.erase(groupId);
		m_scattered.erase(groupId);

		bool isInWorld = false;
		for (const uint64 member : m_groups.at(groupId).members)
		{
			isInWorld = isInWorld || !m_directory.GetShardOf(member).is_nil();

			FollowGroupInClosing(groupId, member);

			const InstanceId target = FindMoveTarget(groupId, member);
			if (const auto move = m_moves.find(member); move != m_moves.end())
			{
				if (move->second.origin != MoveOrigin::Group || move->second.target == target)
				{
					m_scattered.insert(groupId);
					continue;
				}
				CancelMove(member);
			}

			if (!target.is_nil())
			{
				ILOG("Character " << log_hex_digit(member) << " is sent to its group in shard " << target);
				m_directory.Reserve(member, target);
				RequestMove(member, m_moves.insert_or_assign(member, Move{ target }).first->second);
			}
		}

		if (!isInWorld)
		{
			EraseGroup(groupId);
		}
	}

	void ShardService::ServeQueue()
	{
		if (m_isGathering)
		{
			return;
		}

		GatherGroups();
		MaintainClosings();
		ServeLogins();
	}

	void ShardService::ServeLogins()
	{
		std::vector<uint64> served;
		for (const MapId mapId : m_queue.GetMaps())
		{
			while (const std::optional<uint64> characterGuid = m_queue.Front(mapId))
			{
				const PlacementRequest request = m_queued.at(*characterGuid);
				const LoginPlan plan = PlanLogin(BuildInput(request, GetGroupInfo(request)));

				InstanceId shard;
				if (const auto* join = std::get_if<JoinShard>(&plan))
				{
					shard = join->id;
				}
				else if (const auto* open = std::get_if<OpenShard>(&plan))
				{
					shard = m_directory.AddShard(mapId, open->node, m_now());
					OrderShard(open->node, shard, mapId);
				}
				else
				{
					break;
				}

				m_directory.Reserve(*characterGuid, shard);
				m_reservedSince.insert_or_assign(*characterGuid, m_now());
				m_queue.Leave(*characterGuid);
				m_queued.erase(*characterGuid);
				served.push_back(*characterGuid);
			}
		}

		// Last, because the listeners come back with the login.
		for (const uint64 characterGuid : served)
		{
			ILOG("A place is held for character " << log_hex_digit(characterGuid));
			queuePlaceReady(characterGuid);
		}
	}
}
