// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "group_module.h"

#include "sessions/player_manager.h"
#include "sessions/world.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		/// Tells a world node the group of a character, or that it has none.
		void SendGroup(World& world, const uint64 character, const GroupRoster* roster)
		{
			if (!roster)
			{
				world.NotifyPlayerGroupChanged(character, 0);
				return;
			}

			world.NotifyPlayerGroupChanged(character, roster->group, roster->lootMethod, roster->lootThreshold);

			// The group change carries no loot master, and without one nobody could loot.
			world.NotifyPlayerGroupLootMethodChanged(character, roster->lootMethod, roster->lootMaster, roster->lootThreshold);
		}

		/// Sends the group window its content.
		void SendGroupList(Player& player, const GroupRoster& roster)
		{
			player.SendPacket([self = player.GetCharacterGuid(), &roster](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GroupList);
				packet
					<< io::write<uint8>(group_type::Normal)
					<< io::write<uint8>(0) // Assistant
					<< io::write<uint8>(roster.members.size() - 1);
				for (const GroupMember& member : roster.members)
				{
					if (member.character == self)
					{
						continue;
					}

					packet
						<< io::write_dynamic_range<uint8>(member.name)
						<< io::write<uint64>(member.character)
						<< io::write<uint8>(member.isOnline ? group_member_status::Online : group_member_status::Offline)
						<< io::write<uint8>(0)  // Group
						<< io::write<uint8>(0); // Assistant
				}
				packet << io::write<uint64>(roster.leader);
				if (roster.members.size() > 1)
				{
					packet
						<< io::write<uint8>(roster.lootMethod)
						<< io::write<uint64>(roster.lootMaster)
						<< io::write<uint8>(roster.lootThreshold);
				}
				packet.Finish();
			});
		}

		/// Tells the client that its character is in no group any more.
		void SendEmptyGroupList(Player& player)
		{
			player.SendPacket([](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GroupList);
				packet << io::write<uint8>(0) << io::write<uint8>(0) << io::write<uint8>(0) << io::write<uint64>(0);
				packet.Finish();
			});
		}
	}

	GroupModule::GroupModule(MessageBus& bus, PlayerManager& playerManager, GroupSessions& sessions)
		: m_bus(bus)
		, m_playerManager(playerManager)
		, m_sessions(sessions)
	{
		const Endpoint self = bus.GetWorker();
		bus.Handle<GroupRoster>(self, [this](Endpoint, const GroupRoster& message) { OnRoster(message); });
		bus.Handle<GroupDisbanded>(self, [this](Endpoint, const GroupDisbanded& message) { OnDisbanded(message); });
		bus.Handle<GroupInvitation>(self, [this](Endpoint, const GroupInvitation& message) { OnInvitation(message); });
		bus.Handle<GroupInvitationDeclined>(self, [this](Endpoint, const GroupInvitationDeclined& message) { OnInvitationDeclined(message); });
		bus.Handle<GroupResult>(self, [this](Endpoint, const GroupResult& message) { OnResult(message); });
		bus.Handle<GroupMemberStats>(self, [this](const Endpoint sender, const GroupMemberStats& message) { OnMemberStats(sender.GetWorker(), message); });
		bus.Handle<GroupText>(self, [this](Endpoint, const GroupText& message) { OnText(message); });
		bus.Handle<GroupPing>(self, [this](Endpoint, const GroupPing& message) { OnPingReceived(message); });
	}

	void GroupModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		const auto add = [&player, &handlers](const uint16 opCode, auto handler)
		{
			handlers += player.RegisterServiceHandler(opCode, [&player, handler](game::IncomingPacket& packet)
			{
				return player.HasCharacterGuid() ? handler(packet) : PacketParseResult::Disconnect;
			});
		};

		// Requests that consist of who asks, and maybe of a name.
		const auto addPlain = [this, &player, &add](const uint16 opCode, auto makeRequest)
		{
			add(opCode, [this, &player, makeRequest](game::IncomingPacket&)
			{
				SendToService(makeRequest(player.GetCharacterGuid()));
				return PacketParseResult::Pass;
			});
		};
		const auto addNamed = [this, &player, &add](const uint16 opCode, auto makeRequest)
		{
			add(opCode, [this, &player, makeRequest](game::IncomingPacket& packet)
			{
				String name;
				if (!(packet >> io::read_container<uint8>(name)))
				{
					return PacketParseResult::Disconnect;
				}

				SendToService(makeRequest(player.GetCharacterGuid(), std::move(name)));
				return PacketParseResult::Pass;
			});
		};

		addNamed(game::client_realm_packet::GroupInvite, [](const uint64 character, String name) { return InviteToGroup{ character, std::move(name) }; });
		addNamed(game::client_realm_packet::GroupUninvite, [](const uint64 character, String name) { return RemoveFromGroup{ character, std::move(name) }; });
		addPlain(game::client_realm_packet::GroupAccept, [](const uint64 character) { return AcceptGroupInvitation{ character }; });
		addPlain(game::client_realm_packet::GroupDecline, [](const uint64 character) { return DeclineGroupInvitation{ character }; });
		addPlain(game::client_realm_packet::GroupLeave, [](const uint64 character) { return LeaveGroup{ character }; });
		addPlain(game::client_realm_packet::GroupDisband, [](const uint64 character) { return DisbandGroup{ character }; });
		add(game::client_realm_packet::SetLootMethod, [this, &player](game::IncomingPacket& packet) { return OnSetLoot(player, packet); });

		// Like the chat it goes from worker to worker, also while the service is away.
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::PartyPing, [this, &player](game::IncomingPacket& packet)
		{
			return player.HasCharacterGuid() ? OnPing(player, packet) : PacketParseResult::Disconnect;
		});
	}

	void GroupModule::OnCharacterLoading(Player& player, const uint64 characterGuid, const std::function<void()> loaded)
	{
		const uint64 session = player.GetSessionId();
		m_sessions.Begin(session, characterGuid);
		m_bus.Request(m_bus.GetWorker(), Endpoint::Service(ServiceId::Groups), OpenGroup{ characterGuid, session },
			[this, weakPlayer = player.weak_from_this(), loaded](const std::optional<GroupRoster>& roster)
			{
				// OnLoadingAborted has closed the group of a player who is gone.
				const std::shared_ptr<Player> player = weakPlayer.lock();
				if (!player || player->IsDestroyed())
				{
					return;
				}

				if (!roster)
				{
					WLOG("No answer from the group service: a character enters the world without its group");
				}
				else if (roster->group != 0)
				{
					m_sessions.SetRoster(*roster);
				}
				loaded();
			});
	}

	void GroupModule::OnLoadingAborted(Player& player, const uint64 characterGuid)
	{
		m_sessions.Remove(player.GetSessionId());
		SendToService(CloseGroup{ characterGuid, player.GetSessionId() });
	}

	void GroupModule::OnEnteredWorld(Player& player)
	{
		// The group service hears of it from the directory, and sends the group list then.
		if (const std::shared_ptr<World> world = player.GetWorld())
		{
			ShowGroupToWorld(player, *world);
		}
	}

	void GroupModule::OnWorldChanged(Player& player, World& world)
	{
		ShowGroupToWorld(player, world);
	}

	void GroupModule::OnLeftWorld(Player& player)
	{
		m_sessions.Remove(player.GetSessionId());
	}

	void GroupModule::OnStatsReported(Player& player, const std::vector<uint64>& nearbyMembers)
	{
		const CharacterData& data = player.GetCharacterData();

		GroupMemberStats stats;
		stats.character = data.characterId;
		stats.health = static_cast<uint16>(data.hp);
		stats.maxHealth = static_cast<uint16>(data.maxHp);
		stats.powerType = static_cast<uint8>(data.powerType);
		switch (data.powerType)
		{
		case power_type::Mana:
			stats.power = static_cast<uint16>(data.mana);
			stats.maxPower = static_cast<uint16>(data.maxMana);
			break;
		case power_type::Rage:
			stats.power = static_cast<uint16>(data.rage);
			stats.maxPower = static_cast<uint16>(data.maxRage);
			break;
		case power_type::Energy:
			stats.power = static_cast<uint16>(data.energy);
			stats.maxPower = static_cast<uint16>(data.maxEnergy);
			break;
		default:
			break;
		}
		stats.level = static_cast<uint8>(data.level);
		stats.map = data.mapId;
		stats.instance = player.GetWorldInstanceId();
		stats.x = data.position.x;
		stats.y = data.position.y;
		stats.z = data.position.z;

		// Whoever is near sees the character itself.
		std::vector<uint64> except = nearbyMembers;
		except.push_back(data.characterId);
		SendToGroup(data.characterId, stats, except);
	}

	bool GroupModule::OnChatMessage(Player& player, const ChatType type, const String& message)
	{
		if (type != ChatType::Group && type != ChatType::Raid)
		{
			return false;
		}

		const uint64 character = player.GetCharacterGuid();
		if (!SendToGroup(character, GroupText{ character, static_cast<uint8>(type), message }))
		{
			WLOG("Character " << log_hex_digit(character) << " writes to its group, but has none");
		}
		return true;
	}

	PacketParseResult GroupModule::OnSetLoot(const Player& player, game::IncomingPacket& packet)
	{
		SetGroupLoot message{ player.GetCharacterGuid() };
		if (!(packet >> io::read<uint8>(message.method) >> io::read<uint64>(message.master) >> io::read<uint8>(message.threshold)))
		{
			return PacketParseResult::Disconnect;
		}

		SendToService(message);
		return PacketParseResult::Pass;
	}

	PacketParseResult GroupModule::OnPing(const Player& player, game::IncomingPacket& packet)
	{
		GroupPing ping{ player.GetCharacterGuid() };
		if (!(packet >> io::read<uint8>(ping.isUnit)))
		{
			return PacketParseResult::Disconnect;
		}

		const bool isRead = ping.isUnit
			? static_cast<bool>(packet >> io::read_packed_guid(ping.unit))
			: static_cast<bool>(packet >> io::read<float>(ping.x) >> io::read<float>(ping.y) >> io::read<float>(ping.z));
		if (!isRead)
		{
			return PacketParseResult::Disconnect;
		}

		if (!SendToGroup(ping.sender, ping))
		{
			ping.recipients = { ping.sender };
			OnPingReceived(ping);
		}
		return PacketParseResult::Pass;
	}

	void GroupModule::OnRoster(const GroupRoster& roster)
	{
		const RosterChange change = m_sessions.SetRoster(roster);

		for (const uint64 character : change.removed)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(character))
			{
				if (const std::shared_ptr<World> world = player->GetOwningWorld())
				{
					SendGroup(*world, character, nullptr);
				}
				SendEmptyGroupList(*player);
			}
		}

		// In the middle of a map change no world node has the character. The next one gets the group with it.
		for (const uint64 character : change.members)
		{
			Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
			const std::shared_ptr<World> world = player ? player->GetOwningWorld() : nullptr;
			if (world && std::ranges::find(change.joined, character) != change.joined.end())
			{
				SendGroup(*world, character, &roster);
			}
			else if (world && change.isNewLoot)
			{
				world->NotifyPlayerGroupLootMethodChanged(character, roster.lootMethod, roster.lootMaster, roster.lootThreshold);
			}
		}

		for (const GroupMember& member : roster.members)
		{
			Player* const player = member.isOnline ? m_playerManager.GetPlayerByCharacterGuid(member.character) : nullptr;
			if (!player)
			{
				continue;
			}

			if (change.isNewLeader)
			{
				player->SendPacket([&roster](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GroupSetLeader);
					packet << io::write<uint64>(roster.leader);
					packet.Finish();
				});
			}
			SendGroupList(*player, roster);
		}
	}

	void GroupModule::OnDisbanded(const GroupDisbanded& message)
	{
		for (const uint64 character : m_sessions.Disband(message.group))
		{
			Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
			if (!player)
			{
				continue;
			}

			if (!message.isSilent)
			{
				player->SendPacket([](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GroupDestroyed);
					packet.Finish();
				});
			}
			if (const std::shared_ptr<World> world = player->GetOwningWorld())
			{
				SendGroup(*world, character, nullptr);
			}
		}
	}

	void GroupModule::OnInvitation(const GroupInvitation& message)
	{
		if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GroupInvite);
				packet << io::write_dynamic_range<uint8>(message.inviter);
				packet.Finish();
			});
		}
	}

	void GroupModule::OnInvitationDeclined(const GroupInvitationDeclined& message)
	{
		if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GroupDecline);
				packet << io::write_dynamic_range<uint8>(message.name);
				packet.Finish();
			});
		}
	}

	void GroupModule::OnResult(const GroupResult& message)
	{
		if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::PartyCommandResult);
				packet << io::write<uint8>(message.operation) << io::write_dynamic_range<uint8>(message.name) << io::write<uint8>(message.result);
				packet.Finish();
			});
		}
	}

	void GroupModule::OnMemberStats(const WorkerId worker, const GroupMemberStats& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			Player* const player = m_playerManager.GetPlayerByCharacterGuid(recipient);
			if (!player || !m_sessions.IsOnline(recipient, message.character, worker))
			{
				continue;
			}

			player->SendPacket([&message, player](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::PartyMemberStats);
				packet
					<< io::write_packed_guid(message.character)
					<< io::write<uint32>(group_update_flags::Full)
					<< io::write<uint16>(GetReportedMemberStatus(message.map, message.instance, player->GetCharacterData().mapId, player->GetWorldInstanceId()))
					<< io::write<uint16>(message.health)
					<< io::write<uint16>(message.maxHealth)
					<< io::write<uint8>(message.powerType)
					<< io::write<uint16>(message.power)
					<< io::write<uint16>(message.maxPower)
					<< io::write<uint16>(message.level)
					<< io::write<uint32>(message.map)
					<< io::write<float>(message.x)
					<< io::write<float>(message.y)
					<< io::write<float>(message.z);
				packet.Finish();
			});
		}
	}

	void GroupModule::OnText(const GroupText& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(recipient))
			{
				player->SendPacket([&message](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::ChatMessage);
					packet
						<< io::write_packed_guid(message.sender)
						<< io::write<uint8>(message.type)
						<< io::write_range(message.text)
						<< io::write<uint8>(0)  // Chat flags
						<< io::write<uint8>(0); // Chat tag
					packet.Finish();
				});
			}
		}
	}

	void GroupModule::OnPingReceived(const GroupPing& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(recipient))
			{
				player->SendPacket([&message](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::PartyPing);
					packet << io::write_packed_guid(message.sender) << io::write<uint8>(message.isUnit ? 1 : 0);
					if (message.isUnit)
					{
						packet << io::write_packed_guid(message.unit);
					}
					else
					{
						packet << io::write<float>(message.x) << io::write<float>(message.y) << io::write<float>(message.z);
					}
					packet.Finish();
				});
			}
		}
	}

	void GroupModule::ShowGroupToWorld(const Player& player, World& world) const
	{
		// Without a group, only a node that got the character with one needs to hear it.
		const GroupRoster* const roster = m_sessions.GetRoster(player.GetCharacterGuid());
		if (roster || player.GetCharacterData().groupId != 0)
		{
			SendGroup(world, player.GetCharacterGuid(), roster);
		}
	}

	template<class T>
	bool GroupModule::SendToGroup(const uint64 character, const T& message, const std::vector<uint64>& except)
	{
		const auto members = m_sessions.GetOnline(character, except);
		for (const auto& [worker, recipients] : members)
		{
			T copy = message;
			copy.recipients = recipients;
			m_bus.Send(m_bus.GetWorker(), Endpoint::Worker(worker), std::move(copy));
		}
		return !members.empty();
	}

	void GroupModule::OnHubReturned(Player& player)
	{
		const GroupRoster* const roster = player.HasCharacterGuid() ? m_sessions.GetRoster(player.GetCharacterGuid()) : nullptr;
		if (roster)
		{
			SendToService(GroupReturned{ roster->group });
		}
	}
}
