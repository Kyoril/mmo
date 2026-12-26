// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_module.h"

#include "sessions/player_manager.h"
#include "sessions/group_sessions.h"
#include "sessions/world.h"
#include "sessions/world_manager.h"

#include "game/gm_level.h"
#include "game/shard_list.h"
#include "game/world_closing_notice.h"
#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	namespace
	{
		constexpr Endpoint Placement = Endpoint::Service(ServiceId::Placement);

		/// Game masters who type no time get the configured one, which the client sends as 0.
		uint32 toCountdown(const uint32 seconds)
		{
			return seconds > 0 ? seconds : ConfiguredCountdown;
		}
	}

	PlacementModule::PlacementModule(MessageBus& bus, PlayerManager& playerManager, WorldManager& worldManager, const GroupSessions& groups, const proto::Project& project)
		: m_bus(bus)
		, m_playerManager(playerManager)
		, m_worldManager(worldManager)
		, m_groups(groups)
		, m_project(project)
	{
		bus.Handle<QueueMoved>(bus.GetWorker(), [this](Endpoint, const QueueMoved& message) { OnQueueMoved(message); });
		bus.Handle<ShardClosing>(bus.GetWorker(), [this](Endpoint, const ShardClosing& message) { OnShardClosing(message); });
		bus.Handle<InstancesReset>(bus.GetWorker(), [this](Endpoint, const InstancesReset& message) { OnInstancesReset(message); });
		bus.Handle<MoveCharacter>(bus.GetWorker(), [this](Endpoint, const MoveCharacter& message)
		{
			if (Player* const player = FindPlayer(message.character, message.session))
			{
				player->OnMoveOrdered(message);
			}
		});
		bus.Handle<CancelMove>(bus.GetWorker(), [this](Endpoint, const CancelMove& message)
		{
			if (Player* const player = FindPlayer(message.character, message.session))
			{
				player->OnMoveCancelled(message.move);
			}
		});
	}

	void PlacementModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		handlers += player.RegisterServiceHandler(game::client_realm_packet::ResetInstances, [this, &player](game::IncomingPacket&) { return OnResetInstances(player); });
		handlers += player.RegisterServiceHandler(game::client_realm_packet::SwitchWorldNow, [this, &player](game::IncomingPacket&) { return OnSwitchWorldNow(player); });

		const std::pair<uint16, CommandHandler> commands[] = {
			{ game::client_realm_packet::GmShardList, &PlacementModule::OnShardList },
			{ game::client_realm_packet::GmShardGoto, &PlacementModule::OnShardGoto },
			{ game::client_realm_packet::GmShardClose, &PlacementModule::OnShardClose },
			{ game::client_realm_packet::GmShardDrain, &PlacementModule::OnShardDrain },
			{ game::client_realm_packet::GmNodeList, &PlacementModule::OnNodeList },
			{ game::client_realm_packet::GmNodeRetire, &PlacementModule::OnNodeRetire },
			{ game::client_realm_packet::GmNodeRetireCancel, &PlacementModule::OnNodeRetireCancel }
		};
		for (const auto& [opCode, handler] : commands)
		{
			handlers += player.RegisterAutoPacketHandler(opCode, [this, &player, opCode, handler](game::IncomingPacket& packet)
			{
				if (!player.HasGMLevel(gm_level::SeniorGm))
				{
					WLOG("Account " << player.GetAccountName() << " sent shard command " << opCode << " without sufficient rights");
					return PacketParseResult::Pass;
				}
				return (this->*handler)(player, packet);
			});
		}
	}

	Player* PlacementModule::FindPlayer(const uint64 character, const uint64 session) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
		return player && player->GetPlacementSession() == session ? player : nullptr;
	}

	NodeId PlacementModule::FindNode(const String& name) const
	{
		const std::shared_ptr<World> world = m_worldManager.GetWorldByName(name);
		return world ? world->GetNodeId() : 0;
	}

	template<class T, class Answered>
	void PlacementModule::Ask(Player& player, T request, Answered answered)
	{
		m_bus.Request<T>(m_bus.GetWorker(), Placement, std::move(request), [weakPlayer = player.weak_from_this(), answered = std::move(answered)](const std::optional<typename T::Answer>& answer)
		{
			const auto strongPlayer = weakPlayer.lock();
			if (!strongPlayer || !strongPlayer->HasCharacterGuid())
			{
				return;
			}

			if (!answer)
			{
				strongPlayer->SendSystemMessage("The realm did not answer.");
				return;
			}
			answered(*strongPlayer, *answer);
		});
	}

	void PlacementModule::OnQueueMoved(const QueueMoved& message)
	{
		if (Player* const player = m_playerManager.FindWaiting(message.character))
		{
			player->OnQueueMoved(message);
		}
	}

	void PlacementModule::OnShardClosing(const ShardClosing& message)
	{
		Player* const player = FindPlayer(message.character, message.session);
		if (!player)
		{
			return;
		}

		String name;
		if (const GroupRoster* const group = message.other != 0 ? m_groups.GetRoster(message.character) : nullptr)
		{
			const auto member = std::find_if(group->members.begin(), group->members.end(), [&message](const GroupMember& entry) { return entry.character == message.other; });
			if (member != group->members.end())
			{
				name = member->name;
			}
		}
		player->SendWorldClosing(message.notice, message.seconds, name);
	}

	void PlacementModule::OnInstancesReset(const InstancesReset& message)
	{
		const bool isAboutMap = message.result != game::instance_reset_result::NotGroupLeader && message.result != game::instance_reset_result::NothingToReset;
		const proto::MapEntry* const map = isAboutMap ? m_project.maps.getById(message.map) : nullptr;
		for (const uint64 character : message.recipients)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(character))
			{
				player->SendInstanceResetResult(message.result, map ? map->name() : String());
			}
		}
	}

	PacketParseResult PlacementModule::OnResetInstances(const Player& player)
	{
		if (player.HasCharacterGuid())
		{
			m_bus.Send(m_bus.GetWorker(), Placement, ResetInstances{ player.GetCharacterGuid(), player.GetPlacementSession() });
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnSwitchWorldNow(const Player& player)
	{
		if (player.HasCharacterGuid() && player.IsInGame())
		{
			m_bus.Send(m_bus.GetWorker(), Placement, SwitchNow{ player.GetCharacterGuid(), player.GetPlacementSession() });
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnShardList(Player& player, game::IncomingPacket&)
	{
		Ask(player, ListShards(), [this](Player& player, const ShardList& answer)
		{
			game::ShardListData list;
			list.own = player.GetWorldInstanceId();
			for (const ListedShard& shard : answer.shards)
			{
				const std::shared_ptr<World> node = m_worldManager.GetWorldById(shard.node);
				list.shards.push_back({ shard.id, shard.map, node ? node->GetWorldName() : String(), static_cast<ShardState>(shard.state), shard.players, node && node->IsDirect() });
			}
			for (const ListedQueue& queue : answer.queues)
			{
				list.queues.push_back({ queue.map, queue.length });
			}

			player.SendPacket([&list](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GmShardListResult);
				packet << list;
				packet.Finish();
			});
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnShardGoto(Player& player, game::IncomingPacket& packet)
	{
		String prefix;
		if (!(packet >> io::read_container<uint8>(prefix)))
		{
			return PacketParseResult::Disconnect;
		}

		Ask(player, FindShard{ prefix }, [prefix](Player& player, const ShardFound& shard)
		{
			if (!player.IsInGame())
			{
				return;
			}

			if (shard.id.is_nil())
			{
				player.SendSystemMessage("No shard, or more than one, has an id that starts with '" + prefix + "'.");
			}
			else if (shard.id == player.GetWorldInstanceId())
			{
				player.SendSystemMessage("You are already in this shard.");
			}
			else
			{
				player.GotoShard(shard);
			}
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnShardClose(Player& player, game::IncomingPacket& packet)
	{
		CloseShard request;
		if (!(packet >> io::read_container<uint8>(request.prefix) >> io::read<uint32>(request.seconds)))
		{
			return PacketParseResult::Disconnect;
		}
		request.seconds = toCountdown(request.seconds);

		Ask(player, std::move(request), [](Player& player, const OrderResult& result)
		{
			player.SendSystemMessage(result.isDone == 0 ? result.refusal + "." : "The shard closes in " + std::to_string(result.seconds) + " seconds.");
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnShardDrain(Player& player, game::IncomingPacket& packet)
	{
		String prefix;
		if (!(packet >> io::read_container<uint8>(prefix)))
		{
			return PacketParseResult::Disconnect;
		}

		Ask(player, DrainShard{ prefix }, [prefix](Player& player, const OrderResult& result)
		{
			if (result.isDone == 0)
			{
				player.SendSystemMessage("No shard, or more than one, has an id that starts with '" + prefix + "'.");
				return;
			}

			ILOG("Account " << player.GetAccountName() << " drains shard " << prefix);
			player.SendSystemMessage("The shard takes no new players and closes once it is empty.");
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnNodeList(Player& player, game::IncomingPacket&)
	{
		Ask(player, ListNodes(), [this](Player& player, const NodeList& answer)
		{
			game::NodeListData list;
			for (const ListedNode& entry : answer.nodes)
			{
				const std::shared_ptr<World> world = m_worldManager.GetWorldById(entry.id);
				game::NodeListData::Node node{ world ? world->GetWorldName() : String(), entry.isRetiring != 0, entry.players, entry.capacity, entry.shards };
				for (const ListedDungeon& dungeon : answer.dungeons)
				{
					if (dungeon.node == entry.id)
					{
						node.dungeons.push_back({ dungeon.id, dungeon.map, dungeon.players });
					}
				}
				list.nodes.push_back(std::move(node));
			}

			player.SendPacket([&list](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GmNodeListResult);
				packet << list;
				packet.Finish();
			});
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnNodeRetire(Player& player, game::IncomingPacket& packet)
	{
		String name;
		uint32 seconds = 0;
		if (!(packet >> io::read_container<uint8>(name) >> io::read<uint32>(seconds)))
		{
			return PacketParseResult::Disconnect;
		}

		Ask(player, RetireNode{ FindNode(name), toCountdown(seconds) }, [name](Player& player, const OrderResult& result)
		{
			if (result.isDone == 0)
			{
				player.SendSystemMessage(result.refusal + ".");
				return;
			}

			ILOG("Account " << player.GetAccountName() << " retires world node " << name);
			player.SendSystemMessage("The node retires: " + std::to_string(result.players) + " players leave within " + std::to_string(result.seconds) +
				" seconds, " + std::to_string(result.newShards) + " new shards open for them.");
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult PlacementModule::OnNodeRetireCancel(Player& player, game::IncomingPacket& packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		Ask(player, KeepNode{ FindNode(name) }, [name](Player& player, const OrderResult& result)
		{
			if (result.isDone == 0)
			{
				player.SendSystemMessage("No such node is retiring, or it is shutting down already.");
				return;
			}

			ILOG("Account " << player.GetAccountName() << " keeps world node " << name);
			player.SendSystemMessage("The node stays. Shards that are closing already do close.");
		});
		return PacketParseResult::Pass;
	}

	void PlacementModule::OnHubReturned(Player& player)
	{
		if (const std::optional<PlaceReturned> place = player.GetPlace())
		{
			m_bus.Send(m_bus.GetWorker(), Placement, *place);
		}

		// Countdowns ended with the last hub.
		if (player.IsWorldClosingShown())
		{
			player.SendWorldClosing(game::world_closing_notice::StaysOpen, 0, String());
		}
	}
}
