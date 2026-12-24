// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_service.h"

#include "instance_reset.h"

#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"

#include <map>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Placement);

		CharacterPlaced makePlaced(const Placement& placement)
		{
			CharacterPlaced placed;
			placed.result = PlacementResult::Placed;
			placed.node = placement.node;
			placed.instance = placement.shard;
			placed.isGroupFull = placement.groupShardFull;
			placed.isGroupRulePaused = placement.groupRulePaused;
			return placed;
		}

		MapPlace toMapPlace(const DungeonEntrance& entrance)
		{
			return { entrance.mapId, entrance.position.x, entrance.position.y, entrance.position.z, entrance.facing };
		}

		DungeonEntrance toEntrance(const MapPlace& place)
		{
			return { place.map, Vector3(place.x, place.y, place.z), place.facing, InstanceId() };
		}

		constexpr GameTime CleanupInterval = constants::OneMinute;
	}

	PlacementService::PlacementService(MessageBus& bus, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now)
		: m_bus(bus)
		, m_isDungeon(std::move(isDungeon))
		, m_relations(bus)
		, m_shards(limits, nodes, [this](const uint64 character, const uint64 other) { return m_relations.Get(character, other); }, now)
		, m_groups(bus, m_shards)
		, m_dungeons(m_shards.GetDirectory(), m_groups)
		, m_now(std::move(now))
		, m_queuePositionChanged(m_shards.queuePositionChanged.connect([this](const uint64 character, const uint32 position) { SendQueueMoved(character, position); }))
		, m_queuePlaceReady(m_shards.queuePlaceReady.connect([this](const uint64 character) { SendQueueMoved(character, 0); }))
	{
		m_bus.Answer<PlaceCharacter>(Self, [this](const Endpoint sender, const PlaceCharacter& request, const PlacedAnswer& answer)
		{
			OnPlace(sender.GetWorker(), request, answer);
		});
		HandleSession<CharacterArrived>([this](const CharacterArrived& message)
		{
			m_shards.OnEntered(message.character);
			m_dungeons.OnArrived(message.character);
			m_groups.OnArrived(message.character);
		});
		HandleSession<PlacementFailed>([this](const PlacementFailed& message) { m_shards.OnJoinFailed(message.character); });
		HandleSession<LeavePlacement>([this](const LeavePlacement& message) { OnLeave(message.character, message.isConnectionLost != 0); });
		HandleSession<LeaveQueue>([this](const LeaveQueue& message)
		{
			// Who waits has no place, so nothing is left of the session.
			m_sessions.erase(message.character);
			m_shards.CancelQueue(message.character);
		});
		HandleSession<ResetInstances>([this](const ResetInstances& message) { OnResetInstances(message.character); });
	}

	void PlacementService::Update()
	{
		m_shards.Update();
		if (m_now() >= m_nextCleanup)
		{
			m_nextCleanup = m_now() + CleanupInterval;
			m_dungeons.RemoveClosed();
		}
	}

	template<class T, class Handler>
	void PlacementService::HandleSession(Handler handler)
	{
		m_bus.Handle<T>(Self, [this, handler = std::move(handler)](const Endpoint sender, const T& message)
		{
			const auto session = m_sessions.find(message.character);
			if (session != m_sessions.end() && session->second.id == message.session && session->second.worker == sender.GetWorker())
			{
				handler(message);
			}
		});
	}

	void PlacementService::OnPlace(const WorkerId worker, const PlaceCharacter& request, const PlacedAnswer& answer)
	{
		m_sessions.insert_or_assign(request.character, Session{ worker, request.session });
		if (request.hasEntrance != 0)
		{
			m_dungeons.SetEntrance(request.character, toEntrance(request.entrance));
		}

		if (m_isDungeon(request.map))
		{
			PlaceInDungeon(request, answer);
		}
		else
		{
			PlaceOnMap(request, answer);
		}
	}

	void PlacementService::PlaceOnMap(const PlaceCharacter& request, const PlacedAnswer& answer)
	{
		const LocaleIndex locale = static_cast<LocaleIndex>(request.locale);
		if (!request.wanted.is_nil() && m_shards.PlaceInto(request.character, request.wanted, locale))
		{
			CharacterPlaced placed = makePlaced({ m_shards.GetDirectory().Locate(request.wanted)->node, request.wanted });
			placed.isVisitor = 1;
			answer(placed);
			return;
		}

		PlacementRequest place;
		place.characterGuid = request.character;
		place.mapId = request.map;
		place.locale = locale;
		place.isGameMaster = request.isGameMaster != 0;
		if (const GroupPlacement::KnownGroup* const group = m_groups.FindGroupOf(request.character))
		{
			place.groupLeader = group->leader;
			place.groupMembers = group->members;
		}

		if (!request.isLogin)
		{
			m_shards.PlaceInGame(place, [answer](const std::optional<Placement>& placement)
			{
				answer(placement ? makePlaced(*placement) : CharacterPlaced{});
			});
			return;
		}

		m_shards.PlaceAtLogin(place, [answer](const LoginResult& result)
		{
			CharacterPlaced placed;
			if (const auto* const placement = std::get_if<Placement>(&result))
			{
				placed = makePlaced(*placement);
			}
			else if (const auto* const queued = std::get_if<Queued>(&result))
			{
				placed.result = PlacementResult::Queued;
				placed.position = queued->position;
			}
			answer(placed);
		});
	}

	void PlacementService::PlaceInDungeon(const PlaceCharacter& request, const PlacedAnswer& answer)
	{
		const DungeonPlaces::Choice choice = m_dungeons.Choose(request);
		if (choice.outside)
		{
			ILOG("Character " << request.character << " logs in outside of the dungeon map " << request.map << ", its instance is gone");
			PlaceCharacter outside = request;
			outside.map = choice.outside->mapId;
			PlaceOnMap(outside, [answer, place = toMapPlace(*choice.outside)](CharacterPlaced placed)
			{
				placed.isMoved = 1;
				placed.place = place;
				answer(std::move(placed));
			});
			return;
		}

		const std::optional<ShardDirectory::Location> running = m_shards.GetDirectory().LocateDungeon(choice.instance);
		const std::optional<NodeId> node = m_shards.PlaceInDungeon(request.character, request.map, choice.instance, running ? std::optional(running->node) : std::nullopt);
		if (!node)
		{
			answer({});
			return;
		}

		m_dungeons.OnPlaced(request.character, request.map, choice.instance, choice.isVisitor);
		CharacterPlaced placed = makePlaced({ *node, choice.instance });
		placed.isVisitor = choice.isVisitor;
		answer(std::move(placed));
	}

	void PlacementService::OnLeave(const uint64 character, const bool isConnectionLost)
	{
		m_sessions.erase(character);

		// The session may have ended before it heard that the character is in the queue.
		m_shards.CancelQueue(character);
		m_shards.OnLeft(character, isConnectionLost);
	}

	void PlacementService::OnResetInstances(const uint64 character)
	{
		const ShardDirectory& directory = m_shards.GetDirectory();
		const GroupPlacement::KnownGroup* const group = m_groups.FindGroupOf(character);
		const std::optional<ShardDirectory::Location> inside = directory.LocateDungeon(directory.GetDungeonOf(character));

		const InstanceResetPlan plan = PlanInstanceReset(m_dungeons.GetBindings(character), inside.has_value(), !group || group->leader == character,
			[&directory](const InstanceId& instance) { return directory.GetPlayersInDungeon(instance); });
		switch (plan.rejection)
		{
		case instance_reset_rejection::NotGroupLeader:
			SendInstancesReset(0, game::instance_reset_result::NotGroupLeader, { character });
			return;
		case instance_reset_rejection::InsideInstance:
			SendInstancesReset(inside->mapId, game::instance_reset_result::PlayersInside, { character });
			return;
		case instance_reset_rejection::NothingBound:
			SendInstancesReset(0, game::instance_reset_result::NothingToReset, { character });
			return;
		default:
			break;
		}

		for (const InstanceResetEntry& entry : plan.blocked)
		{
			// The leader is told why nothing happened, everyone still inside is told to leave.
			SendInstancesReset(entry.mapId, game::instance_reset_result::PlayersInside, { character });
			SendInstancesReset(entry.mapId, game::instance_reset_result::BlockedByYou, entry.occupants);
		}

		for (const InstanceResetEntry& entry : plan.reset)
		{
			SendInstancesReset(entry.mapId, game::instance_reset_result::Success, m_dungeons.GetBound(entry.instanceId));
			m_shards.CloseDungeon(entry.instanceId);
			ILOG("Character " << character << " reset instance " << entry.instanceId << " of map " << entry.mapId);
		}
	}

	void PlacementService::SendInstancesReset(const MapId map, const uint8 result, const std::vector<uint64>& characters)
	{
		std::map<WorkerId, std::vector<uint64>> recipients;
		for (const uint64 character : characters)
		{
			if (const auto session = m_sessions.find(character); session != m_sessions.end())
			{
				recipients[session->second.worker].push_back(character);
			}
		}

		for (auto& [worker, listed] : recipients)
		{
			m_bus.Send(Self, Endpoint::Worker(worker), InstancesReset{ map, result, std::move(listed) });
		}
	}

	void PlacementService::SendQueueMoved(const uint64 character, const uint32 position)
	{
		if (const auto session = m_sessions.find(character); session != m_sessions.end())
		{
			m_bus.Send(Self, Endpoint::Worker(session->second.worker), QueueMoved{ character, session->second.id, position });
		}
	}
}
