// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_service.h"

#include "cluster_description.h"
#include "instance_reset.h"
#include "services/directory/directory_messages.h"
#include "services/operations/operations_messages.h"

#include "game/shutdown_countdown.h"
#include "game/world_closing_notice.h"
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

	PlacementService::PlacementService(MessageBus& bus, AsyncDungeonDatabase& database, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now)
		: m_bus(bus)
		, m_isDungeon(std::move(isDungeon))
		, m_relations(bus)
		, m_shards(limits, nodes, *this, [this](const uint64 character, const RelationVisitor& visit) { m_relations.ForEach(character, visit); }, now)
		, m_records(database)
		, m_groups(bus, m_shards, m_records)
		, m_dungeons(m_shards.GetDirectory(), m_groups, m_records)
		, m_now(std::move(now))
		, m_queuePositionChanged(m_shards.queuePositionChanged.connect([this](const uint64 character, const uint32 position) { SendQueueMoved(character, position); }))
		, m_queuePlaceReady(m_shards.queuePlaceReady.connect([this](const uint64 character) { SendQueueMoved(character, 0); }))
		, m_closingNotice(m_shards.closingNotice.connect([this](const uint64 character, const ClosingNotice& notice) { SendClosingNotice(character, notice); }))
		, m_placeReturned(m_shards.placeReturned.connect([this](const uint64 character, const bool isInWorld)
		{
			m_dungeons.OnReturned(character);
			if (isInWorld)
			{
				m_dungeons.OnArrived(character);
			}
			m_groups.OnArrived(character);
		}))
	{
		m_bus.Answer<PlaceCharacter>(Self, [this](const Endpoint sender, const PlaceCharacter& request, const PlacedAnswer& answer)
		{
			OnPlace(sender.GetWorker(), request, answer);
		});
		m_bus.Handle<PlaceReturned>(Self, [this](const Endpoint sender, const PlaceReturned& message) { OnPlaceReturned(sender.GetWorker(), message); });
		m_bus.Answer<HoldPlace>(Self, [this](const Endpoint sender, const HoldPlace& request, const std::function<void(PlaceHeld)>& answer)
		{
			OnHold(sender.GetWorker(), request, answer);
		});
		HandleSession<DropHeldPlace>([this](const DropHeldPlace& message) { m_shards.DropHeld(message.character); });
		HandleSession<CharacterArrived>([this](const CharacterArrived& message)
		{
			m_shards.OnEntered(message.character);
			if (m_shards.IsReturning(message.character))
			{
				return;
			}
			m_dungeons.OnArrived(message.character);
			m_groups.OnArrived(message.character);
			SendCountdown(message.character);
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
		HandleSession<MoveEnded>([this](const MoveEnded& message)
		{
			if (message.isGivenUp != 0)
			{
				m_shards.OnMoveGivenUp(message.character, message.move);
			}
			else
			{
				m_shards.OnMoveFailed(message.character, message.move);
			}
		});
		HandleSession<TakeReservedPlace>([this](const TakeReservedPlace& message)
		{
			m_shards.PlaceInto(message.character, message.instance, m_shards.GetDirectory().GetLocaleOf(message.character));
		});
		HandleSession<SwitchNow>([this](const SwitchNow& message) { OnSwitchNow(message.character); });
		m_bus.Answer<OrderMove>(Self, [this](const Endpoint sender, const OrderMove& request, const std::function<void(MoveOrdered)>& answer)
		{
			answer({ FindSession(request.character, request.session, sender.GetWorker()) && m_shards.OrderMove(request.character, request.target) });
		});
		m_bus.Subscribe<ShutdownAnnounced>(Self, [this](const ShutdownAnnounced& event) { m_shards.SetMergingPaused(event.seconds != ShutdownCountdownCancelled); });
		m_bus.Subscribe<WorkerGone>(Self, [this](const WorkerGone& event) { OnWorkerGone(event.worker); });
		HandleCommands();
	}

	void PlacementService::Load()
	{
		m_records.Load([this](const DungeonData& data) { m_dungeons.Restore(data); });
	}

	void PlacementService::Gather(const uint64 lastMove)
	{
		m_isGathering = true;
		m_shards.Gather(lastMove);
	}

	void PlacementService::OnPlaceReturned(const WorkerId worker, const PlaceReturned& place)
	{
		m_sessions.insert_or_assign(place.character, Session{ worker, place.session });
		if (place.instance.is_nil())
		{
			m_waited.push_back(place);
			return;
		}
		m_shards.AddReturned(place);
	}

	void PlacementService::Open(const std::vector<NodeId>& awaited)
	{
		m_isGathering = false;
		m_shards.Open(awaited);
		for (const auto& ask : std::exchange(m_untilOpen, {}))
		{
			ask();
		}

		// The queue is gone. They ask for a place again and get in line anew if there is none.
		for (const PlaceReturned& waited : std::exchange(m_waited, {}))
		{
			if (const auto session = m_sessions.find(waited.character); session != m_sessions.end() && session->second.id == waited.session)
			{
				SendQueueMoved(waited.character, 0);
			}
		}
	}

	void PlacementService::Update()
	{
		m_shards.Update();
		if (m_now() >= m_nextCleanup && !m_shards.IsWaitingForNodes())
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
			if (FindSession(message.character, message.session, sender.GetWorker()))
			{
				handler(message);
			}
		});
	}

	const PlacementService::Session* PlacementService::FindSession(const uint64 character, const uint64 session, const WorkerId worker) const
	{
		const auto it = m_sessions.find(character);
		return it != m_sessions.end() && it->second.id == session && it->second.worker == worker ? &it->second : nullptr;
	}

	void PlacementService::OnPlace(const WorkerId worker, const PlaceCharacter& request, const PlacedAnswer& answer)
	{
		m_sessions.insert_or_assign(request.character, Session{ worker, request.session });
		if (request.hasEntrance != 0)
		{
			m_dungeons.SetEntrance(request.character, toEntrance(request.entrance));
		}

		if (m_isGathering)
		{
			m_untilOpen.push_back([this, worker, request, answer]()
			{
				if (FindSession(request.character, request.session, worker))
				{
					Place(request, answer);
				}
			});
			return;
		}
		Place(request, answer);
	}

	void PlacementService::Place(const PlaceCharacter& request, const PlacedAnswer& answer)
	{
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

		const PlacementRequest place = MakeRequest(request.character, request.map, request.locale, request.isGameMaster != 0);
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

	PlacementRequest PlacementService::MakeRequest(const uint64 character, const MapId map, const uint8 locale, const bool isGameMaster) const
	{
		PlacementRequest request;
		request.characterGuid = character;
		request.mapId = map;
		request.locale = static_cast<LocaleIndex>(locale);
		request.isGameMaster = isGameMaster;
		if (const GroupPlacement::KnownGroup* const group = m_groups.FindGroupOf(character))
		{
			request.groupLeader = group->leader;
			request.groupMembers = group->members;
		}
		return request;
	}

	void PlacementService::OnHold(const WorkerId worker, const HoldPlace& request, const std::function<void(PlaceHeld)>& answer)
	{
		if (!FindSession(request.character, request.session, worker))
		{
			answer({ 0 });
			return;
		}

		if (m_isDungeon(request.map))
		{
			PlaceCharacter visit;
			visit.character = request.character;
			visit.map = request.map;
			visit.wanted = request.wanted;

			// A dungeon has no limit, so there is nothing to hold.
			const bool isRunning = m_shards.GetDirectory().LocateDungeon(m_dungeons.Choose(visit).instance).has_value();
			answer({ isRunning || m_shards.CanHostDungeon(request.character, request.map) });
			return;
		}

		if (!request.wanted.is_nil() && m_shards.HoldIn(request.character, request.wanted))
		{
			answer({ 1 });
			return;
		}
		m_shards.HoldInGame(MakeRequest(request.character, request.map, request.locale, request.isGameMaster != 0), [answer](const bool isHeld) { answer({ isHeld }); });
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

	void PlacementService::OnWorkerGone(const WorkerId worker)
	{
		std::vector<uint64> lost;
		for (const auto& [character, session] : m_sessions)
		{
			if (session.worker == worker)
			{
				lost.push_back(character);
			}
		}

		for (const uint64 character : lost)
		{
			m_sessions.erase(character);
		}
		m_shards.OnWorkerLost(lost);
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

	void PlacementService::RequestMove(const uint64 character, const uint64 move, const InstanceId& target, const NodeId targetNode, const MoveKind kind)
	{
		if (const auto session = m_sessions.find(character); session != m_sessions.end())
		{
			m_bus.Send(Self, Endpoint::Worker(session->second.worker), MoveCharacter{ character, session->second.id, move, target, targetNode, kind });
		}
	}

	void PlacementService::CancelMove(const uint64 character, const uint64 move)
	{
		if (const auto session = m_sessions.find(character); session != m_sessions.end())
		{
			m_bus.Send(Self, Endpoint::Worker(session->second.worker), mmo::CancelMove{ character, session->second.id, move });
		}
	}

	void PlacementService::OnSwitchNow(const uint64 character)
	{
		// Whoever is on the way already hears nothing. Everybody else sees again how things are.
		if (!m_shards.SwitchNow(character) && !m_shards.IsMoving(character) && !SendCountdown(character))
		{
			SendShardClosing(character, game::world_closing_notice::Ended, 0);
		}
	}

	void PlacementService::SendClosingNotice(const uint64 character, const ClosingNotice& notice)
	{
		using Kind = ClosingNotice::Kind;

		switch (notice.kind)
		{
		case Kind::Countdown:
			SendShardClosing(character, game::world_closing_notice::Countdown, notice.remaining);
			break;
		case Kind::SwitchFailed:
			SendShardClosing(character, game::world_closing_notice::SwitchFailed, notice.remaining);
			break;
		case Kind::Reopened:
			SendShardClosing(character, game::world_closing_notice::StaysOpen, notice.remaining);
			break;
		case Kind::GroupSwitches:
			SendShardClosing(character, game::world_closing_notice::GroupSwitches, notice.remaining, notice.other);
			break;
		}
	}

	bool PlacementService::SendCountdown(const uint64 character)
	{
		const std::optional<GameTime> remaining = m_shards.GetClosingTime(character);
		if (remaining)
		{
			SendShardClosing(character, game::world_closing_notice::Countdown, *remaining);
		}
		return remaining.has_value();
	}

	void PlacementService::SendShardClosing(const uint64 character, const uint8 notice, const GameTime remaining, const uint64 other)
	{
		if (const auto session = m_sessions.find(character); session != m_sessions.end())
		{
			m_bus.Send(Self, Endpoint::Worker(session->second.worker), ShardClosing{ character, session->second.id, notice, static_cast<uint32>(remaining / constants::OneSecond), other });
		}
	}

	void PlacementService::HandleCommands()
	{
		m_bus.Answer<FindShard>(Self, [this](Endpoint, const FindShard& request, const std::function<void(ShardFound)>& answer)
		{
			const InstanceId id = m_shards.GetDirectory().FindByPrefix(request.prefix);
			const std::optional<ShardDirectory::Location> location = m_shards.GetDirectory().Locate(id);
			answer(location ? ShardFound{ id, location->mapId, location->node } : ShardFound{});
		});
		m_bus.Answer<ListShards>(Self, [this](Endpoint, const ListShards&, const std::function<void(ShardList)>& answer) { answer(MakeShardList()); });
		m_bus.Answer<ListNodes>(Self, [this](Endpoint, const ListNodes&, const std::function<void(NodeList)>& answer) { answer(MakeNodeList()); });
		m_bus.Answer<DescribeCluster>(Self, [this](Endpoint, const DescribeCluster&, const std::function<void(ClusterDescription)>& answer) { answer(MakeClusterDescription(m_shards)); });
		m_bus.Answer<CloseShard>(Self, [this](Endpoint, const CloseShard& request, const ResultAnswer& answer)
		{
			const GameTime countdown = GetCountdown(request.seconds);
			OrderResult result;
			if (const auto refusal = m_shards.CloseShard(m_shards.GetDirectory().FindByPrefix(request.prefix), countdown))
			{
				result.isUnknown = refusal->reason == ClosingRefusal::Reason::UnknownShard;
				result.refusal = DescribeRefusal(*refusal);
			}
			else
			{
				result.isDone = 1;
				result.seconds = static_cast<uint32>(countdown / constants::OneSecond);
			}
			answer(std::move(result));
		});
		m_bus.Answer<DrainShard>(Self, [this](Endpoint, const DrainShard& request, const ResultAnswer& answer)
		{
			OrderResult result;
			result.isDone = m_shards.Drain(m_shards.GetDirectory().FindByPrefix(request.prefix));
			answer(std::move(result));
		});
		m_bus.Answer<RetireNode>(Self, [this](Endpoint, const RetireNode& request, const ResultAnswer& answer)
		{
			const GameTime countdown = GetCountdown(request.seconds);
			const std::variant<RetirePlan, RetireRefusal> outcome = m_shards.RetireNode(request.node, countdown);
			OrderResult result;
			if (const auto* const refusal = std::get_if<RetireRefusal>(&outcome))
			{
				result.isUnknown = refusal->reason == RetireRefusal::Reason::UnknownNode;
				result.refusal = DescribeRefusal(*refusal);
			}
			else
			{
				const RetirePlan& plan = std::get<RetirePlan>(outcome);
				result.isDone = 1;
				result.seconds = static_cast<uint32>(countdown / constants::OneSecond);
				result.players = plan.players;
				result.newShards = plan.newShards;
			}
			answer(std::move(result));
		});
		m_bus.Answer<KeepNode>(Self, [this](Endpoint, const KeepNode& request, const ResultAnswer& answer)
		{
			OrderResult result;
			result.isDone = m_shards.CancelRetiring(request.node);
			answer(std::move(result));
		});
	}

	GameTime PlacementService::GetCountdown(const uint32 seconds) const
	{
		return seconds == ConfiguredCountdown ? m_shards.GetLimits().closeCountdown : constants::OneSecond * seconds;
	}

	ShardList PlacementService::MakeShardList() const
	{
		ShardList list;
		for (const ShardInfo& shard : m_shards.GetDirectory().List())
		{
			list.shards.push_back({ shard.id, shard.mapId, shard.node, static_cast<uint8>(shard.state), shard.players });
		}
		for (const auto& [map, length] : m_shards.GetQueues())
		{
			list.queues.push_back({ map, length });
		}
		return list;
	}

	NodeList PlacementService::MakeNodeList() const
	{
		NodeList list;
		const ClusterInfo cluster = m_shards.GetDirectory().Describe();
		for (const NodeInfo& node : cluster.nodes)
		{
			list.nodes.push_back({ node.id, node.isRetiring, node.players, node.playerCapacity, node.shards });
		}
		for (const DungeonInfo& dungeon : cluster.dungeons)
		{
			list.dungeons.push_back({ dungeon.id, dungeon.mapId, dungeon.node, dungeon.players });
		}
		return list;
	}
}
