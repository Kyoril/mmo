// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_service.h"

#include "log/default_log_levels.h"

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
	}

	PlacementService::PlacementService(MessageBus& bus, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now)
		: m_bus(bus)
		, m_isDungeon(std::move(isDungeon))
		, m_relations(bus)
		, m_shards(limits, nodes, [this](const uint64 character, const uint64 other) { return m_relations.Get(character, other); }, std::move(now))
		, m_groups(bus, m_shards)
		, m_queuePositionChanged(m_shards.queuePositionChanged.connect([this](const uint64 character, const uint32 position) { SendQueueMoved(character, position); }))
		, m_queuePlaceReady(m_shards.queuePlaceReady.connect([this](const uint64 character) { SendQueueMoved(character, 0); }))
	{
		m_bus.Answer<PlaceCharacter>(Self, [this](const Endpoint sender, const PlaceCharacter& request, const PlacedAnswer& answer)
		{
			OnPlace(sender.GetWorker(), request, answer);
		});
		HandleSession<CharacterArrived>([this](const CharacterArrived& message) { OnArrived(message.character); });
		HandleSession<PlacementFailed>([this](const PlacementFailed& message) { m_shards.OnJoinFailed(message.character); });
		HandleSession<LeavePlacement>([this](const LeavePlacement& message) { OnLeave(message.character, message.isConnectionLost != 0); });
		HandleSession<LeaveQueue>([this](const LeaveQueue& message)
		{
			// Who waits has no place, so nothing is left of the session.
			m_sessions.erase(message.character);
			m_shards.CancelQueue(message.character);
		});
	}

	void PlacementService::Update()
	{
		m_shards.Update();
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
		Session& session = m_sessions[request.character];
		if (session.id != request.session || session.worker != worker)
		{
			session = { worker, request.session };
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
		const InstanceId instance = GenerateInstanceId();
		const std::optional<NodeId> node = m_shards.PlaceInDungeon(request.character, request.map, instance, std::nullopt);
		answer(node ? makePlaced({ *node, instance }) : CharacterPlaced{});
	}

	void PlacementService::OnArrived(const uint64 character)
	{
		m_shards.OnEntered(character);
		m_groups.OnArrived(character);
	}

	void PlacementService::OnLeave(const uint64 character, const bool isConnectionLost)
	{
		m_sessions.erase(character);

		// The session may have ended before it heard that the character is in the queue.
		m_shards.CancelQueue(character);
		m_shards.OnLeft(character, isConnectionLost);
	}

	void PlacementService::SendQueueMoved(const uint64 character, const uint32 position)
	{
		if (const auto session = m_sessions.find(character); session != m_sessions.end())
		{
			m_bus.Send(Self, Endpoint::Worker(session->second.worker), QueueMoved{ character, session->second.id, position });
		}
	}
}
