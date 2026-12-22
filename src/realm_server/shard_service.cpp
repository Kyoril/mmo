// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_service.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>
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

	ShardService::ShardService(const ShardLimits& limits, IShardNodeLink& link, RelationLookup relation, std::function<GameTime()> now)
		: m_limits(sanitizeLimits(limits))
		, m_link(link)
		, m_relation(std::move(relation))
		, m_now(std::move(now))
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
		m_directory.Reserve(characterGuid, shard);
		m_moves.insert_or_assign(characterGuid, Move{ current->node, shard, true });
		return true;
	}

	bool ShardService::IsMoveOrdered(const uint64 characterGuid) const
	{
		const auto it = m_moves.find(characterGuid);
		return it != m_moves.end() && it->second.isOrdered;
	}

	void ShardService::OnMoveFailed(const uint64 characterGuid)
	{
		const auto it = m_moves.find(characterGuid);
		if (it == m_moves.end())
		{
			return;
		}

		Move& move = it->second;
		if (move.isOrdered)
		{
			m_moves.erase(it);
			m_directory.ClearReservation(characterGuid);
			ServeQueue();
			return;
		}

		++move.failures;
		move.retryAt = m_now() + (move.failures < MaxMoveFailures ? MoveRetryTime : MovePauseTime);
		WLOG("Character " << log_hex_digit(characterGuid) << " could not be sent to shard " << move.target << " (" << move.failures << " times in a row)");
	}

	void ShardService::OnMoveGivenUp(const uint64 characterGuid)
	{
		const auto it = m_moves.find(characterGuid);
		if (it == m_moves.end())
		{
			return;
		}

		if (it->second.isOrdered)
		{
			OnMoveFailed(characterGuid);
			return;
		}

		it->second.failures = 0;
		RequestMove(characterGuid, it->second);
	}

	std::optional<NodeId> ShardService::PlaceInDungeon(const uint64 characterGuid, const MapId mapId, const std::optional<NodeId> existingNode)
	{
		const std::optional<NodeId> node = existingNode ? existingNode : ChooseNode(m_directory.BuildNodes(mapId, characterGuid), 0);
		if (!node)
		{
			return std::nullopt;
		}

		BeginPlacement(characterGuid);
		m_directory.EnterDungeon(characterGuid, *node, m_now());
		ServeQueue();
		return node;
	}

	void ShardService::OnLeft(const uint64 characterGuid, const bool connectionLost)
	{
		if (connectionLost)
		{
			m_lostConnections.insert_or_assign(characterGuid, m_now());
		}
		else
		{
			m_lostConnections.erase(characterGuid);
		}

		OnJoinFailed(characterGuid);
	}

	void ShardService::OnJoinFailed(const uint64 characterGuid)
	{
		CancelMove(characterGuid);
		BeginPlacement(characterGuid);
		m_directory.Leave(characterGuid, m_now());
		ServeQueue();
	}

	void ShardService::OnEntered(const uint64 characterGuid)
	{
		m_arrived.insert(characterGuid);
		m_directory.ConfirmArrival(characterGuid, m_now());
	}

	void ShardService::ReconcileGroup(const uint64 groupId, const uint64 leader, const std::vector<uint64>& members)
	{
		Group& group = m_groups[groupId];
		for (const uint64 member : group.members)
		{
			if (std::find(members.begin(), members.end(), member) == members.end())
			{
				CancelGroupMove(member);
			}
		}

		group.leader = leader;
		group.members = members;
		ServeQueue();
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
		m_groups.erase(it);
		ServeQueue();
	}

	void ShardService::OnLeftGroup(const uint64 characterGuid)
	{
		CancelGroupMove(characterGuid);
		for (auto& [groupId, group] : m_groups)
		{
			std::erase(group.members, characterGuid);
		}
		ServeQueue();
	}

	void ShardService::CancelQueue(const uint64 characterGuid)
	{
		m_queue.Leave(characterGuid);
		m_queued.erase(characterGuid);
		if (m_reservedSince.erase(characterGuid) > 0)
		{
			m_directory.ClearReservation(characterGuid);
			ServeQueue();
		}
	}

	void ShardService::OnNodeChanged(const NodeId node, std::vector<MapId> maps, const uint32 capacity)
	{
		m_directory.SetNode(node, std::move(maps), capacity);
		ServeQueue();
	}

	void ShardService::OnInstanceCountChanged(const NodeId node, const uint32 instances)
	{
		m_directory.SetInstanceCount(node, instances);
	}

	void ShardService::OnNodeLost(const NodeId node)
	{
		std::vector<Assignment> waiting;
		for (const InstanceId& shard : m_directory.RemoveNode(node))
		{
			for (Assignment& assignment : TakeWaiting(shard))
			{
				waiting.push_back(std::move(assignment));
			}
		}

		Reassign(std::move(waiting), false);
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
		Reassign(TakeWaiting(id), true);
		ServeQueue();
	}

	void ShardService::OnShardClosed(const InstanceId id)
	{
		if (!m_directory.Locate(id))
		{
			return;
		}

		ILOG("Shard " << id << " is closed");
		m_directory.RemoveShard(id);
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
		const GameTime now = m_now();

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

		std::erase_if(m_reservedSince, [this, now](const auto& entry)
		{
			if (now < entry.second + ReservationTime)
			{
				return false;
			}

			m_directory.ClearReservation(entry.first);
			return true;
		});

		ServeQueue();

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

			const InstanceId shardId = m_directory.GetShardOf(member);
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
		const PlacementRequest& request = assignment.request;
		BeginPlacement(request.characterGuid);

		const AssignmentInput input = BuildInput(request, GetGroupInfo(request));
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
		m_lostConnections.erase(request.characterGuid);
		m_directory.Enter(request.characterGuid, shard, request.locale, m_now());

		if (m_directory.Locate(shard)->state == ShardState::Creating)
		{
			m_waiting[shard].push_back(std::move(assignment));
			return;
		}

		Answer(assignment, shard);
	}

	void ShardService::Answer(const Assignment& assignment, const InstanceId shard) const
	{
		const GroupInfo group = GetGroupInfo(assignment.request);
		const bool isApart = !group.shard.is_nil() && group.shard != shard;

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

		// Wherever the character goes now, it left the node that was asked to send it.
		if (m_moves.erase(characterGuid) > 0)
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

		const NodeId node = it->second.node;
		m_moves.erase(it);
		m_directory.ClearReservation(characterGuid);
		m_link.CancelMove(node, characterGuid);
	}

	void ShardService::CancelGroupMove(const uint64 characterGuid)
	{
		if (!IsMoveOrdered(characterGuid))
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
			m_link.RequestMove(move.node, characterGuid, move.target, target->node);
		}
	}

	InstanceId ShardService::FindMoveTarget(const Group& group, const uint64 characterGuid) const
	{
		const InstanceId currentId = m_directory.GetShardOf(characterGuid);
		const std::optional<ShardDirectory::Location> current = m_directory.Locate(currentId);
		if (!current || !m_arrived.contains(characterGuid))
		{
			return InstanceId{};
		}

		std::map<uint64, InstanceId> memberShards;
		for (const uint64 member : group.members)
		{
			const InstanceId shardId = m_directory.GetShardOf(member);
			if (const std::optional<ShardDirectory::Location> shard = m_directory.Locate(shardId); shard && shard->mapId == current->mapId)
			{
				memberShards.emplace(member, shardId);
			}
		}

		const InstanceId target = FindGroupShard(group.leader, memberShards);
		if (target == currentId || m_directory.Locate(target)->state != ShardState::Open ||
			m_directory.IsGroupRulePaused(characterGuid, current->mapId, m_now()))
		{
			return InstanceId{};
		}

		// The same decision the character meets when it asks for a place there. Relations and
		// language have no say in the group rule.
		AssignmentInput input = m_directory.BuildInput(characterGuid, current->mapId, LocaleIndex::enUS, m_limits,
			[](uint64, uint64) { return SocialRelation::None; });
		input.groupShard = target;
		const InGamePlan plan = PlanInGame(input);
		const auto* join = std::get_if<JoinShard>(&plan);
		return join && join->rule == AssignmentRule::Group ? target : InstanceId{};
	}

	void ShardService::GatherGroups()
	{
		// Runs with every change, so it must cost nothing as long as there is nowhere to go.
		const bool hasTargets = m_directory.HasParallelShards();

		for (auto it = m_groups.begin(); it != m_groups.end();)
		{
			const Group& group = it->second;
			bool isInWorld = false;
			for (const uint64 member : group.members)
			{
				isInWorld = isInWorld || !m_directory.GetShardOf(member).is_nil();

				const InstanceId target = hasTargets ? FindMoveTarget(group, member) : InstanceId{};
				if (const auto move = m_moves.find(member); move != m_moves.end())
				{
					if (move->second.isOrdered || move->second.target == target)
					{
						continue;
					}
					CancelMove(member);
				}

				if (!target.is_nil())
				{
					const NodeId node = m_directory.Locate(m_directory.GetShardOf(member))->node;
					ILOG("Character " << log_hex_digit(member) << " is sent to its group in shard " << target);
					m_directory.Reserve(member, target);
					RequestMove(member, m_moves.insert_or_assign(member, Move{ node, target }).first->second);
				}
			}

			// Whoever comes back reports the group again.
			it = isInWorld ? std::next(it) : m_groups.erase(it);
		}
	}

	void ShardService::ServeQueue()
	{
		GatherGroups();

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
