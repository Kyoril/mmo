// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "services/guilds/guild_messages.h"
#include "sessions/guild_sessions.h"

#include <map>

namespace mmo
{
	class PlayerManager;

	/// The sessions' side of the guilds. The guild service owns the guilds and decides who may do what; this module
	/// passes on what the clients want and shows them what the service says.
	///
	/// Only the positions of guild mates come from the workers themselves, because they change all the time.
	///
	/// While the GUILD subsystem is off, guild requests and guild chat are answered with
	/// guild_command_result::Disabled and no events are sent. Guild queries (names above heads) keep working, and
	/// deleted characters still leave their guild.
	class GuildModule final : public RealmModule
	{
	public:
		explicit GuildModule(MessageBus& bus, PlayerManager& playerManager);

	public:
		[[nodiscard]] const char* GetName() const override { return "Guild"; }

		[[nodiscard]] std::optional<game::Subsystem> GetSubsystem() const override { return game::subsystem::Guild; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		void OnCharacterLoading(Player& player, uint64 characterGuid, std::function<void()> loaded) override;

		void OnLoadingAborted(Player& player, uint64 characterGuid) override;

		void OnEnteredWorld(Player& player) override;

		void OnLeftWorld(Player& player) override;

		bool OnChatMessage(Player& player, ChatType type, const String& message) override;

	private:
		/// Reads a name from a packet and sends the request that @p makeRequest makes of it.
		template<class F>
		PacketParseResult OnNamed(const Player& player, game::IncomingPacket& packet, F makeRequest);

		PacketParseResult OnMotd(const Player& player, game::IncomingPacket& packet);
		PacketParseResult OnRoster(const Player& player);

		/// Sends the player the last known positions of its online guild mates in its world instance.
		PacketParseResult OnMemberPositions(Player& player);

		/// Tells the player the name of a guild.
		PacketParseResult OnQuery(Player& player, game::IncomingPacket& packet);

		void OnMembership(const GuildMembership& message);
		void OnResult(const GuildResult& message);
		void OnInvitation(const GuildInvitation& message);
		void OnInvitationDeclined(const GuildInvitationDeclined& message);
		void OnEvent(const GuildEventOccurred& message);
		void OnText(const GuildText& message);
		void OnRemoved(const RemovedFromGuild& message);
		void OnRosterReceived(const GuildRoster& message);
		[[nodiscard]] GuildPositions FindPositions(const FindGuildPositions& request) const;

		/// Gets the player of a character who may be told about guilds now, or nullptr.
		[[nodiscard]] Player* FindPlayer(uint64 characterGuid) const;

		template<class T>
		void SendToService(T message)
		{
			m_bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Guilds), std::move(message));
		}

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		GuildSessions m_sessions;

		/// Time of the last answered member position request, by session.
		std::map<uint64, GameTime> m_lastPositionRequest;
	};

	/// Sends a guild command result to the player's client.
	void SendGuildCommandResult(Player& player, uint8 command, uint8 result, const String& playerName);
}
