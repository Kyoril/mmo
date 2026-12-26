// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "guild.h"
#include "guild_messages.h"

#include "base/id_generator.h"
#include "game/guild_info.h"
#include "services/directory/directory_messages.h"

#include <map>
#include <set>
#include <unordered_map>

namespace mmo
{
	/// Owns the guilds: their members and ranks, invitations, guild chat and who hears about what.
	///
	/// Changes show at once and are written behind, in the order they were made. Only founding a guild waits for the
	/// database. Requests name the character; the guild is always the one it is a member of.
	class GuildService final : public NonCopyable
	{
	public:
		explicit GuildService(MessageBus& bus, AsyncGuildDatabase& database);

	public:
		/// Loads all guilds. Has to be done before anybody logs in.
		/// @remarks Throws in the message loop if it fails: a realm without its guilds must not start.
		void Load();

		/// Whether all guilds are loaded.
		[[nodiscard]] bool IsLoaded() const { return m_isLoaded; }

	public:
		/// Everybody who was online before this hub has been heard of. Tells the workers the guilds of their characters.
		void OnServicesOpen();

	private:
		struct OwnedGuild
		{
			Guild guild;

			/// How many members each worker has online.
			std::map<WorkerId, uint32> workers;
		};

		struct OnlineCharacter
		{
			WorkerId worker = 0;
			uint64 session = 0;
			CharacterProfile profile;

			/// Whether its guild was told that it is online.
			bool isAnnounced = false;
		};

		struct Invitation
		{
			uint64 guild = 0;
			uint64 inviter = 0;
		};

	private:
		void OnInvite(const InviteToGuild& message);
		void OnFoundForInvitation(uint64 inviter, const String& name, const std::optional<CharacterFound>& found);
		void OnAccept(uint64 character);
		void OnDecline(uint64 character);
		void OnRemove(const RemoveFromGuild& message);
		void OnChangeRank(const ChangeGuildRank& message);
		void OnLeave(uint64 character);
		void OnDisband(uint64 character);
		void OnSetMotd(const SetGuildMotd& message);
		void OnSay(const SayInGuild& message);
		void OnCreate(const CreateGuild& message);
		void OnCreated(GuildData data, bool success);
		void OnAskRoster(uint64 character);
		[[nodiscard]] GuildFound Find(uint64 guildId) const;

		void OnOnline(const CharacterOnline& event);
		void OnInWorld(const CharacterInWorld& event);
		void OnOffline(const CharacterOffline& event);
		void OnLevelChanged(const CharacterLevelChanged& event);
		void OnRenamed(const CharacterRenamed& event);
		void OnDeleted(uint64 character);

		/// Takes over a guild whose members are in no other one.
		void AddGuild(GuildData data);
		void Disband(uint64 guildId);

		/// Takes a member out of its guild, everywhere but in the eyes of the other members.
		void RemoveMember(OwnedGuild& owned, uint64 character);

		/// Gets the guild of a character, or nullptr if it is in none.
		[[nodiscard]] OwnedGuild* FindGuildOf(uint64 character);

		/// Like FindGuildOf, but tells the character if it is in none.
		[[nodiscard]] OwnedGuild* RequireGuildOf(uint64 character, game::guild_command::Type command);

		void AddToWorker(OwnedGuild& owned, WorkerId worker);
		void RemoveFromWorker(OwnedGuild& owned, WorkerId worker);

		/// Tells a worker which workers have members of the guild online.
		void SendWorkers(const OwnedGuild& owned, WorkerId receiver);
		void SendWorkersToAll(const OwnedGuild& owned);

		void SendMembership(uint64 character, const OnlineCharacter& online);
		void SendResult(uint64 character, game::guild_command::Type command, game::guild_command_result::Type result, const String& name = String());

		/// Tells all members who are online, except one.
		void Announce(const OwnedGuild& owned, GuildEvent event, const std::vector<String>& arguments, uint64 except = 0);

		/// Gets the members who are online, by worker.
		/// @param permission Only members with one of these permissions, 0 for all.
		[[nodiscard]] std::map<WorkerId, std::vector<uint64>> GetRecipients(const OwnedGuild& owned, uint32 permission, uint64 except) const;

		/// Sends a message to the worker of a character. Dropped if the character is offline.
		template<class T>
		void SendTo(const uint64 character, T message)
		{
			if (const auto online = m_online.find(character); online != m_online.end())
			{
				m_bus.Send(Endpoint::Service(ServiceId::Guilds), Endpoint::Worker(online->second.worker), std::move(message));
			}
		}

		/// Writes a change of a guild to the database. The changes of all guilds are written in the order they were
		/// made: who leaves one guild and joins or founds another must not be stored in both.
		template<class... Parameters, class... Arguments>
		void Store(uint64 guildId, void(IGuildDatabase::*method)(Parameters...), Arguments&&... arguments);

	private:
		MessageBus& m_bus;
		AsyncGuildDatabase& m_database;
		bool m_isLoaded = false;
		IdGenerator<uint64> m_guildIds{ 1 };
		std::unordered_map<uint64, OwnedGuild> m_guilds;

		/// The guild of every character that is in one.
		std::unordered_map<uint64, uint64> m_guildOf;
		std::unordered_map<uint64, OnlineCharacter> m_online;

		/// By invited character.
		std::unordered_map<uint64, Invitation> m_invitations;

		/// Names of all guilds, including those that are being founded.
		std::set<String> m_names;

		/// Characters whose guild is being founded.
		std::set<uint64> m_founders;
	};
}
