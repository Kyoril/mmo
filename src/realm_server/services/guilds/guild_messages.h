// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

#include <vector>

namespace mmo
{
	/// Event of the guild service: these characters are in this guild now, online or not. Comes for every guild
	/// after the start and at every change.
	struct GuildChanged
	{
		static constexpr MessageId Id = MessageId::GuildChanged;

		/// 0 if the characters are in no guild any more.
		uint64 guild = 0;
		std::vector<uint64> characters;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(guild);
			WriteList(writer, characters);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(guild)) && ReadList(reader, characters); }
	};

	/// Worker to guilds: a character invites somebody to its guild. Answered with GuildResult.
	struct InviteToGuild
	{
		static constexpr MessageId Id = MessageId::InviteToGuild;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to guilds: a character accepts its invitation. Ignored if there is none any more.
	struct AcceptGuildInvitation
	{
		static constexpr MessageId Id = MessageId::AcceptGuildInvitation;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to guilds: a character declines its invitation. Ignored if there is none any more.
	struct DeclineGuildInvitation
	{
		static constexpr MessageId Id = MessageId::DeclineGuildInvitation;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to guilds: a character removes somebody from its guild. Answered with GuildResult if it cannot.
	struct RemoveFromGuild
	{
		static constexpr MessageId Id = MessageId::RemoveFromGuild;

		uint64 character = 0;

		/// Upper and lower case do not count.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to guilds: a character changes the rank of somebody in its guild by one. Answered with GuildResult if it
	/// cannot.
	struct ChangeGuildRank
	{
		static constexpr MessageId Id = MessageId::ChangeGuildRank;

		uint64 character = 0;

		/// Upper and lower case do not count.
		String name;

		/// 1 for a higher rank, 0 for a lower one.
		uint8 promote = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name) << io::write<uint8>(promote); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name) >> io::read<uint8>(promote); }
	};

	/// Worker to guilds: a character leaves its guild. The leader takes the guild with it. Answered with GuildResult.
	struct LeaveGuild
	{
		static constexpr MessageId Id = MessageId::LeaveGuild;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to guilds: a character disbands the guild it leads. Answered with GuildResult if it cannot.
	struct DisbandGuild
	{
		static constexpr MessageId Id = MessageId::DisbandGuild;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Worker to guilds: a character changes the message of the day of its guild. Ignored if it may not.
	struct SetGuildMotd
	{
		static constexpr MessageId Id = MessageId::SetGuildMotd;

		uint64 character = 0;
		String motd;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint16>(motd); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint16>(motd); }
	};

	/// Worker to guilds: a character writes to its guild. Ignored if it may not.
	struct SayInGuild
	{
		static constexpr MessageId Id = MessageId::SayInGuild;

		uint64 character = 0;
		uint8 isOfficerChat = 0;
		String text;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(isOfficerChat) << io::write_dynamic_range<uint16>(text); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(isOfficerChat) >> io::read_container<uint16>(text); }
	};

	/// Worker to guilds: a character founds a guild. Ignored if the name is taken or the character is in a guild.
	struct CreateGuild
	{
		static constexpr MessageId Id = MessageId::CreateGuild;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to guilds: a character wants to see the members of its guild. Answered with GuildRoster.
	struct AskGuildRoster
	{
		static constexpr MessageId Id = MessageId::AskGuildRoster;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Answer of the guild service to FindGuild.
	struct GuildFound
	{
		static constexpr MessageId Id = MessageId::GuildFound;

		uint8 exists = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(exists) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(exists) >> io::read_container<uint8>(name); }
	};

	/// Request to the guild service: what is the name of this guild?
	struct FindGuild
	{
		static constexpr MessageId Id = MessageId::FindGuild;
		using Answer = GuildFound;

		uint64 guild = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(guild); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(guild)); }
	};

	/// Guilds to worker: the guild of a character. Comes at every login and at every change.
	struct GuildMembership
	{
		static constexpr MessageId Id = MessageId::GuildMembership;

		uint64 character = 0;
		uint64 session = 0;

		/// 0 if it is in none.
		uint64 guild = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint64>(guild); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint64>(guild); }
	};

	/// Guilds to worker: which workers have members of this guild online. Goes to all of them whenever that changes.
	struct GuildWorkers
	{
		static constexpr MessageId Id = MessageId::GuildWorkers;

		uint64 guild = 0;
		std::vector<uint64> workers;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(guild);
			WriteList(writer, workers);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(guild)) && ReadList(reader, workers); }
	};

	/// Guilds to worker: what became of a request.
	struct GuildResult
	{
		static constexpr MessageId Id = MessageId::GuildResult;

		uint64 character = 0;

		/// A game::guild_command::Type.
		uint8 command = 0;

		/// A game::guild_command_result::Type.
		uint8 result = 0;

		/// The name the result is about. May be empty.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(command) << io::write<uint8>(result) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(command) >> io::read<uint8>(result) >> io::read_container<uint8>(name); }
	};

	/// Guilds to worker: a character is invited to a guild.
	struct GuildInvitation
	{
		static constexpr MessageId Id = MessageId::GuildInvitation;

		uint64 character = 0;
		String inviter;
		String guildName;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(inviter) << io::write_dynamic_range<uint8>(guildName); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(inviter) >> io::read_container<uint8>(guildName); }
	};

	/// Guilds to worker: somebody declined the invitation of a character.
	struct GuildInvitationDeclined
	{
		static constexpr MessageId Id = MessageId::GuildInvitationDeclined;

		uint64 character = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Guilds to worker: something happened in a guild. For these of the worker's characters.
	struct GuildEventOccurred
	{
		static constexpr MessageId Id = MessageId::GuildEventOccurred;

		/// A guild_event::Type.
		uint8 event = 0;
		std::vector<String> arguments;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(event);
			WriteList(writer, arguments);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint8>(event)) && ReadList(reader, arguments) && ReadList(reader, recipients); }
	};

	/// Guilds to worker: somebody wrote to a guild. For these of the worker's characters.
	struct GuildText
	{
		static constexpr MessageId Id = MessageId::GuildText;

		uint64 sender = 0;
		uint8 isOfficerChat = 0;
		String text;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(sender) << io::write<uint8>(isOfficerChat) << io::write_dynamic_range<uint16>(text);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(sender) >> io::read<uint8>(isOfficerChat) >> io::read_container<uint16>(text)) && ReadList(reader, recipients); }
	};

	/// Guilds to worker: a character was removed from its guild.
	struct RemovedFromGuild
	{
		static constexpr MessageId Id = MessageId::RemovedFromGuild;

		uint64 character = 0;
		String remover;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(remover); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(remover); }
	};

	/// A rank in a roster.
	struct GuildRankEntry
	{
		/// guild_rank_permissions bits.
		uint32 permissions = 0;
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(permissions) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(permissions) >> io::read_container<uint8>(name); }
	};

	/// A member in a roster.
	struct GuildRosterEntry
	{
		uint64 character = 0;
		uint8 isOnline = 0;
		String name;
		uint32 rank = 0;
		uint32 level = 0;
		uint32 classId = 0;
		uint32 raceId = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(isOnline) << io::write_dynamic_range<uint8>(name) << io::write<uint32>(rank) << io::write<uint32>(level) << io::write<uint32>(classId) << io::write<uint32>(raceId); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(isOnline) >> io::read_container<uint8>(name) >> io::read<uint32>(rank) >> io::read<uint32>(level) >> io::read<uint32>(classId) >> io::read<uint32>(raceId); }
	};

	/// Guilds to worker: show the members of its guild to a character.
	struct GuildRoster
	{
		static constexpr MessageId Id = MessageId::GuildRoster;

		uint64 character = 0;
		String motd;
		std::vector<GuildRankEntry> ranks;
		std::vector<GuildRosterEntry> members;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write_dynamic_range<uint16>(motd);
			WriteList(writer, ranks);
			WriteList(writer, members);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(character) >> io::read_container<uint16>(motd)) && ReadList(reader, ranks) && ReadList(reader, members); }
	};
}
