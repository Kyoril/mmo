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
		const std::optional<ShardInfo> info = m_directory.Find(shard);
		if (!info || info->state == ShardState::Creating)
		{
			return false;
		}

		DropWaiting(characterGuid);
		m_directory.Enter(characterGuid, shard, locale, m_now());
		ServeQueue();
		return true;
	}

	std::optional<NodeId> ShardService::PlaceInDungeon(const uint64 characterGuid, const MapId mapId, const std::optional<NodeId> existingNode)
	{
		const std::optional<NodeId> node = existingNode ? existingNode : ChooseNode(m_directory.BuildNodes(mapId, characterGuid), 0);
		if (!node)
		{
			return std::nullopt;
		}

		DropWaiting(characterGuid);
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
		DropWaiting(characterGuid);
		m_directory.Leave(characterGuid, m_now());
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
		if (!m_directory.Find(id))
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
			const std::optional<ShardInfo> shard = m_directory.Find(id);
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

		if (now >= m_lastPositionUpdate + PositionUpdateInterval)
		{
			for (const auto& [characterGuid, position] : m_queue.TakeChangedPositions())
			{
				m_lastPositionUpdate = now;
				queuePositionChanged(characterGuid, position);
			}
		}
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
			if (const std::optional<ShardInfo> shard = m_directory.Find(shardId); shard && shard->mapId == request.mapId)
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
		DropWaiting(request.characterGuid);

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

		const std::optional<ShardInfo> shard = m_directory.Find(reserved);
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

		if (m_directory.Find(shard)->state == ShardState::Creating)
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
		placement.node = m_directory.Find(shard)->node;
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

	void ShardService::ServeQueue()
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
