// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "guild_module.h"

#include "sessions/player_manager.h"

#include "base/clock.h"
#include "game/guild_info.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace mmo
{
	GuildModule::GuildModule(MessageBus& bus, PlayerManager& playerManager)
		: m_bus(bus)
		, m_playerManager(playerManager)
	{
		const Endpoint self = bus.GetWorker();
		bus.Handle<GuildMembership>(self, [this](Endpoint, const GuildMembership& message) { OnMembership(message); });
		bus.Handle<GuildWorkers>(self, [this](Endpoint, const GuildWorkers& message)
		{
			std::vector<WorkerId> workers;
			for (const uint64 worker : message.workers)
			{
				workers.push_back(static_cast<WorkerId>(worker));
			}
			m_sessions.SetWorkers(message.guild, std::move(workers));
		});
		bus.Handle<GuildResult>(self, [this](Endpoint, const GuildResult& message) { OnResult(message); });
		bus.Handle<GuildInvitation>(self, [this](Endpoint, const GuildInvitation& message) { OnInvitation(message); });
		bus.Handle<GuildInvitationDeclined>(self, [this](Endpoint, const GuildInvitationDeclined& message) { OnInvitationDeclined(message); });
		bus.Handle<GuildEventOccurred>(self, [this](Endpoint, const GuildEventOccurred& message) { OnEvent(message); });
		bus.Handle<GuildText>(self, [this](Endpoint, const GuildText& message) { OnText(message); });
		bus.Handle<RemovedFromGuild>(self, [this](Endpoint, const RemovedFromGuild& message) { OnRemoved(message); });
		bus.Handle<GuildRoster>(self, [this](Endpoint, const GuildRoster& message) { OnRosterReceived(message); });
		bus.Answer<FindGuildPositions>(self, [this](Endpoint, const FindGuildPositions& request, const std::function<void(GuildPositions)>& answer) { answer(FindPositions(request)); });
	}

	void GuildModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		// Every guild request is refused while the subsystem is off. The command byte of the answer
		// names the closest command; the client shows the same message for any of them.
		const auto add = [this, &player, &handlers](const uint16 opCode, const game::guild_command::Type command, auto handler)
		{
			handlers += player.RegisterAutoPacketHandler(opCode, [this, &player, command, handler](game::IncomingPacket& packet)
			{
				if (!IsAvailableTo(player))
				{
					SendGuildCommandResult(player, command, game::guild_command_result::Disabled, "");
					return PacketParseResult::Pass;
				}

				if (player.RefuseWithoutServices())
				{
					return PacketParseResult::Pass;
				}

				return player.HasCharacterGuid() ? handler(packet) : PacketParseResult::Disconnect;
			});
		};

		// Requests that consist of who asks, and maybe of a name.
		const auto addPlain = [this, &player, &add](const uint16 opCode, const game::guild_command::Type command, auto makeRequest)
		{
			add(opCode, command, [this, &player, makeRequest](game::IncomingPacket&)
			{
				SendToService(makeRequest(player.GetCharacterGuid()));
				return PacketParseResult::Pass;
			});
		};
		const auto addNamed = [this, &player, &add](const uint16 opCode, const game::guild_command::Type command, auto makeRequest)
		{
			add(opCode, command, [this, &player, makeRequest](game::IncomingPacket& packet) { return OnNamed(player, packet, makeRequest); });
		};

		addNamed(game::client_realm_packet::GuildInvite, game::guild_command::Invite, [](const uint64 character, String name) { return InviteToGuild{ character, std::move(name) }; });
		addNamed(game::client_realm_packet::GuildRemove, game::guild_command::Uninvite, [](const uint64 character, String name) { return RemoveFromGuild{ character, std::move(name) }; });
		addNamed(game::client_realm_packet::GuildPromote, game::guild_command::Promote, [](const uint64 character, String name) { return ChangeGuildRank{ character, std::move(name), 1 }; });
		addNamed(game::client_realm_packet::GuildDemote, game::guild_command::Demote, [](const uint64 character, String name) { return ChangeGuildRank{ character, std::move(name), 0 }; });
		addPlain(game::client_realm_packet::GuildLeave, game::guild_command::Leave, [](const uint64 character) { return LeaveGuild{ character }; });
		addPlain(game::client_realm_packet::GuildDisband, game::guild_command::Disband, [](const uint64 character) { return DisbandGuild{ character }; });
		addPlain(game::client_realm_packet::GuildAccept, game::guild_command::Invite, [](const uint64 character) { return AcceptGuildInvitation{ character }; });
		addPlain(game::client_realm_packet::GuildDecline, game::guild_command::Invite, [](const uint64 character) { return DeclineGuildInvitation{ character }; });
		add(game::client_realm_packet::GuildMotd, game::guild_command::SetMOTD, [this, &player](game::IncomingPacket& packet) { return OnMotd(player, packet); });

		// The roster is requested by the guild panel, which the client keeps closed while the
		// subsystem is off; a request that still arrives is dropped without an answer.
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::GuildRoster, [this, &player](game::IncomingPacket&)
		{
			return IsAvailableTo(player) && !player.RefuseWithoutServices() ? OnRoster(player) : PacketParseResult::Pass;
		});

		// Polled by the client's world map and minimap. Like the roster, a request that arrives
		// while the subsystem is off is dropped without an answer.
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::GuildMemberPositions, [this, &player](game::IncomingPacket&)
		{
			return IsAvailableTo(player) ? OnMemberPositions(player) : PacketParseResult::Pass;
		});

		// Names above heads, also while the subsystem is off.
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::GuildQuery, [this, &player](game::IncomingPacket& packet)
		{
			return OnQuery(player, packet);
		});

#if MMO_WITH_DEV_COMMANDS
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::GuildCreate, [this, &player](game::IncomingPacket& packet)
		{
			if (!IsAvailableTo(player))
			{
				player.SendSystemMessage("Guilds are disabled (GUILD subsystem is off).");
				return PacketParseResult::Pass;
			}

			if (!player.HasCharacterGuid())
			{
				return PacketParseResult::Disconnect;
			}

			if (player.RefuseWithoutServices())
			{
				return PacketParseResult::Pass;
			}

			return OnNamed(player, packet, [](const uint64 character, String name) { return CreateGuild{ character, std::move(name) }; });
		});
#endif
	}

	void GuildModule::OnCharacterLoading(Player& player, const uint64 characterGuid, const std::function<void()> loaded)
	{
		// The service tells the guild as soon as the directory knows the character.
		m_sessions.Begin(player.GetSessionId(), characterGuid);
		loaded();
	}

	void GuildModule::OnLoadingAborted(Player& player, uint64)
	{
		m_sessions.Remove(player.GetSessionId());
	}

	void GuildModule::OnEnteredWorld(Player& player)
	{
		// What was loaded from the database may be older than what the service knows.
		const std::optional<uint64> guild = m_sessions.GetGuild(player.GetSessionId());
		if (guild && *guild != player.GetCharacterData().guildId)
		{
			player.GuildChange(*guild);
		}
	}

	void GuildModule::OnLeftWorld(Player& player)
	{
		m_sessions.Remove(player.GetSessionId());
		m_lastPositionRequest.erase(player.GetSessionId());
	}

	bool GuildModule::OnChatMessage(Player& player, const ChatType type, const String& message)
	{
		if (type != ChatType::Guild && type != ChatType::GuildOfficer)
		{
			return false;
		}

		if (!IsAvailableTo(player))
		{
			SendGuildCommandResult(player, game::guild_command::Invite, game::guild_command_result::Disabled, "");
			return true;
		}

		if (player.RefuseWithoutServices())
		{
			return true;
		}

		SendToService(SayInGuild{ player.GetCharacterGuid(), static_cast<uint8>(type == ChatType::GuildOfficer ? 1 : 0), message });
		return true;
	}

	template<class F>
	PacketParseResult GuildModule::OnNamed(const Player& player, game::IncomingPacket& packet, F makeRequest)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		SendToService(makeRequest(player.GetCharacterGuid(), std::move(name)));
		return PacketParseResult::Pass;
	}

	PacketParseResult GuildModule::OnMotd(const Player& player, game::IncomingPacket& packet)
	{
		String motd;
		if (!(packet >> io::read_container<uint8>(motd)))
		{
			return PacketParseResult::Disconnect;
		}

		SendToService(SetGuildMotd{ player.GetCharacterGuid(), std::move(motd) });
		return PacketParseResult::Pass;
	}

	PacketParseResult GuildModule::OnRoster(const Player& player)
	{
		if (player.HasCharacterGuid())
		{
			SendToService(AskGuildRoster{ player.GetCharacterGuid() });
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult GuildModule::OnMemberPositions(Player& player)
	{
		if (!player.HasCharacterGuid())
		{
			return PacketParseResult::Pass;
		}

		// The client polls every few seconds; anything faster is dropped instead of answered.
		const GameTime now = GetAsyncTimeMs();
		GameTime& lastRequest = m_lastPositionRequest[player.GetSessionId()];
		if (lastRequest != 0 && now < lastRequest + constants::OneSecond)
		{
			return PacketParseResult::Pass;
		}
		lastRequest = now;

		const uint64 guild = m_sessions.GetGuild(player.GetSessionId()).value_or(0);
		if (guild == 0)
		{
			return PacketParseResult::Pass;
		}

		// Only mates in the same world instance: someone in another copy of a dungeon must not
		// show up on this player's map of it.
		const uint64 self = player.GetCharacterGuid();
		const FindGuildPositions request{ guild, player.GetCharacterData().mapId, player.GetWorldInstanceId() };
		GatherGuildPositions(m_bus, m_bus.GetWorker(), m_sessions.GetWorkers(guild), request,
			[weakPlayer = std::weak_ptr(player.shared_from_this()), self](std::vector<GuildPosition> positions)
			{
				const std::shared_ptr<Player> player = weakPlayer.lock();
				if (!player || player->IsDestroyed() || player->GetCharacterGuid() != self)
				{
					return;
				}

				std::erase_if(positions, [self](const GuildPosition& entry) { return entry.character == self; });
				positions.resize(std::min<size_t>(positions.size(), std::numeric_limits<uint16>::max()));
				player->SendPacket([&positions](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GuildMemberPositions);
					packet << io::write<uint16>(positions.size());
					for (const GuildPosition& entry : positions)
					{
						packet
							<< io::write<uint64>(entry.character)
							<< io::write_dynamic_range<uint8>(entry.name)
							<< io::write<float>(entry.x)
							<< io::write<float>(entry.z);
					}
					packet.Finish();
				});
			});
		return PacketParseResult::Pass;
	}

	PacketParseResult GuildModule::OnQuery(Player& player, game::IncomingPacket& packet)
	{
		uint64 guild = 0;
		if (!(packet >> io::read_packed_guid(guild)))
		{
			return PacketParseResult::Disconnect;
		}

		m_bus.Request(m_bus.GetWorker(), Endpoint::Service(ServiceId::Guilds), FindGuild{ guild },
			[weakPlayer = std::weak_ptr(player.shared_from_this()), guild](const std::optional<GuildFound>& found)
			{
				const std::shared_ptr<Player> player = weakPlayer.lock();
				if (!found || !player || player->IsDestroyed())
				{
					return;
				}

				player->SendPacket([&found, guild](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GuildQueryResponse);
					packet << io::write_packed_guid(guild) << io::write<uint8>(found->exists);
					if (found->exists)
					{
						GuildInfo info;
						info.id = guild;
						info.name = found->name;
						packet << info;
					}
					packet.Finish();
				});
			});
		return PacketParseResult::Pass;
	}

	void GuildModule::OnMembership(const GuildMembership& message)
	{
		m_sessions.SetGuild(message.session, message.character, message.guild);

		// OnEnteredWorld does it for a session that has not got its character yet.
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character);
		if (player && player->GetSessionId() == message.session && player->GetCharacterData().guildId != message.guild)
		{
			player->GuildChange(message.guild);
		}
	}

	void GuildModule::OnResult(const GuildResult& message)
	{
		if (Player* const player = FindPlayer(message.character))
		{
			SendGuildCommandResult(*player, message.command, message.result, message.name);
		}
	}

	void GuildModule::OnInvitation(const GuildInvitation& message)
	{
		if (Player* const player = FindPlayer(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GuildInvite);
				packet << io::write_dynamic_range<uint8>(message.inviter) << io::write_dynamic_range<uint8>(message.guildName);
				packet.Finish();
			});
		}
	}

	void GuildModule::OnInvitationDeclined(const GuildInvitationDeclined& message)
	{
		if (Player* const player = FindPlayer(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GuildDecline);
				packet << io::write_dynamic_range<uint8>(message.name);
				packet.Finish();
			});
		}
	}

	void GuildModule::OnEvent(const GuildEventOccurred& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			if (Player* const player = FindPlayer(recipient))
			{
				player->SendPacket([&message](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::GuildEvent);
					packet << io::write<uint8>(message.event) << io::write<uint8>(message.arguments.size());
					for (const String& argument : message.arguments)
					{
						packet << io::write_dynamic_range<uint8>(argument);
					}
					packet.Finish();
				});
			}
		}
	}

	void GuildModule::OnText(const GuildText& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			if (Player* const player = FindPlayer(recipient))
			{
				player->SendPacket([&message](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::ChatMessage);
					packet
						<< io::write_packed_guid(message.sender)
						<< io::write<uint8>(static_cast<uint8>(message.isOfficerChat ? ChatType::GuildOfficer : ChatType::Guild))
						<< io::write_range(message.text)
						<< io::write<uint8>(0)  // Chat flags
						<< io::write<uint8>(0); // Chat tag
					packet.Finish();
				});
			}
		}
	}

	void GuildModule::OnRemoved(const RemovedFromGuild& message)
	{
		if (Player* const player = FindPlayer(message.character))
		{
			player->SendPacket([&message](game::OutgoingPacket& packet)
			{
				// The client tells the removed player who removed them
				packet.Start(game::realm_client_packet::GuildUninvite);
				packet << io::write_dynamic_range<uint8>(message.remover);
				packet.Finish();
			});
		}
	}

	void GuildModule::OnRosterReceived(const GuildRoster& message)
	{
		Player* const player = FindPlayer(message.character);
		if (!player)
		{
			return;
		}

		player->SendPacket([&message](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::GuildRoster);
			packet
				<< io::write<uint32>(message.members.size())
				<< io::write<uint32>(message.ranks.size())
				<< io::write_dynamic_range<uint16>(message.motd);
			for (const GuildRankEntry& rank : message.ranks)
			{
				packet << io::write<uint32>(rank.permissions) << io::write_dynamic_range<uint8>(rank.name);
			}
			for (const GuildRosterEntry& member : message.members)
			{
				packet
					<< io::write<uint64>(member.character)
					<< io::write<uint8>(member.isOnline)
					<< io::write_dynamic_range<uint8>(member.name)
					<< io::write<uint32>(member.rank)
					<< io::write<uint32>(member.level)
					<< io::write<uint32>(member.classId)
					<< io::write<uint32>(member.raceId);
			}
			packet.Finish();
		});
	}

	GuildPositions GuildModule::FindPositions(const FindGuildPositions& request) const
	{
		GuildPositions result;
		for (const uint64 member : m_sessions.GetMembers(request.guild))
		{
			const Player* const player = m_playerManager.GetPlayerByCharacterGuid(member);
			if (player && player->GetWorldInstanceId() == request.instance && player->GetCharacterData().mapId == request.map)
			{
				const Vector3& position = player->GetCharacterData().position;
				result.positions.push_back({ member, player->GetCharacterName(), position.x, position.z });
			}
		}
		return result;
	}

	Player* GuildModule::FindPlayer(const uint64 characterGuid) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		return player && IsAvailableTo(*player) ? player : nullptr;
	}

	void SendGuildCommandResult(Player& player, const uint8 command, const uint8 result, const String& playerName)
	{
		player.SendPacket([command, result, &playerName](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::GuildCommandResult);
			packet
				<< io::write<uint8>(command)
				<< io::write<uint8>(result)
				<< io::write_dynamic_range<uint8>(playerName);
			packet.Finish();
		});
	}
}
