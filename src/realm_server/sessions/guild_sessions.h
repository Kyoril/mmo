// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

#include "game/game.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Where a guild mate is.
	struct GuildPosition
	{
		uint64 character = 0;
		String name;
		float x = 0.0f;
		float z = 0.0f;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name) << io::write<float>(x) << io::write<float>(z);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name) >> io::read<float>(x) >> io::read<float>(z);
		}
	};

	/// Answer of a worker to FindGuildPositions.
	struct GuildPositions
	{
		static constexpr MessageId Id = MessageId::GuildPositions;

		std::vector<GuildPosition> positions;

		void Write(io::Writer& writer) const { WriteList(writer, positions); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, positions); }
	};

	/// Request to a worker: where are its members of this guild that are in this world instance?
	struct FindGuildPositions
	{
		static constexpr MessageId Id = MessageId::FindGuildPositions;
		using Answer = GuildPositions;

		uint64 guild = 0;
		uint32 map = 0;
		InstanceId instance;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(guild) << io::write<uint32>(map) << instance; }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(guild) >> io::read<uint32>(map) >> instance); }
	};

	/// Knows which sessions of a worker play members of which guilds, and which workers have the other members,
	/// as the guild service told it.
	class GuildSessions final
	{
	public:
		/// A session is going to play a character, instead of any other. Its guild is not known until SetGuild.
		void Begin(uint64 session, uint64 character);

		/// The character is in this guild, or in none if it is 0. Ignored if the session does not play it.
		void SetGuild(uint64 session, uint64 character, uint64 guild);

		/// The session plays no character any more. Harmless if it did not.
		void Remove(uint64 session);

		/// These workers have members of the guild online. Ignored for a guild without a member here.
		void SetWorkers(uint64 guild, std::vector<WorkerId> workers);

		/// Gets the guild of the character a session plays, 0 if it is in none, nullopt if that is not known.
		[[nodiscard]] std::optional<uint64> GetGuild(uint64 session) const;

		/// Gets the members of a guild that are played here.
		[[nodiscard]] std::set<uint64> GetMembers(uint64 guild) const;

		/// Gets the workers that have members of a guild online. Empty if it has none here.
		[[nodiscard]] std::vector<WorkerId> GetWorkers(uint64 guild) const;

	private:
		struct Session
		{
			uint64 character = 0;
			std::optional<uint64> guild;
		};

		struct GuildEntry
		{
			std::set<uint64> sessions;
			std::vector<WorkerId> workers;
		};

	private:
		void LeaveGuild(uint64 session, const Session& entry);

	private:
		std::unordered_map<uint64, Session> m_sessions;

		/// Guilds with at least one session.
		std::unordered_map<uint64, GuildEntry> m_guilds;
	};

	/// Asks workers for the positions of their guild members.
	/// @param worker The worker that asks. May be one of @p workers.
	/// @param completed Called once, when all have answered or their time is over, with what arrived.
	void GatherGuildPositions(MessageBus& bus, Endpoint worker, const std::vector<WorkerId>& workers, const FindGuildPositions& request, std::function<void(std::vector<GuildPosition>)> completed);
}
