// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "game_protocol/game_protocol.h"

#include <vector>

namespace mmo
{
	/// A guild with its ranks and members, and the rules about who may do what.
	///
	/// Rank 0 is the leader, a higher number is a lower rank.
	class Guild final
	{
	public:
		explicit Guild(GuildData data);

	public:
		[[nodiscard]] uint64 GetId() const { return m_data.id; }
		[[nodiscard]] const String& GetName() const { return m_data.name; }
		[[nodiscard]] uint64 GetLeader() const { return m_data.leaderGuid; }
		[[nodiscard]] const String& GetMotd() const { return m_data.motd; }
		[[nodiscard]] const std::vector<GuildRank>& GetRanks() const { return m_data.ranks; }
		[[nodiscard]] const std::vector<GuildMember>& GetMembers() const { return m_data.members; }

		/// Gets a member, or nullptr if the character is none.
		[[nodiscard]] const GuildMember* FindMember(uint64 character) const;

		/// Gets a member by name, or nullptr if there is none. Upper and lower case do not count.
		[[nodiscard]] const GuildMember* FindMember(const String& name) const;

		/// Whether a character is a member whose rank has one of these guild_rank_permissions.
		[[nodiscard]] bool HasPermission(uint64 character, uint32 permission) const;

		/// Whether members of a rank have one of these guild_rank_permissions.
		[[nodiscard]] bool RankHasPermission(uint32 rank, uint32 permission) const;

		[[nodiscard]] uint32 GetLowestRank() const;

		/// Whether @p actor may remove @p target. Only members of a lower rank can be removed.
		[[nodiscard]] game::guild_command_result::Type CanRemove(uint64 actor, uint64 target) const;

		/// Whether @p actor may change the rank of @p target by one. Nobody can raise somebody to their own rank,
		/// so there is never a second leader.
		[[nodiscard]] game::guild_command_result::Type CanChangeRank(uint64 actor, uint64 target, bool promote) const;

		/// Adds a member. The character must not be one already.
		void Add(GuildMember member);
		void Remove(uint64 character);
		void SetRank(uint64 character, uint32 rank);
		void SetLevel(uint64 character, uint32 level);
		void SetName(uint64 character, String name);
		void SetMotd(String motd) { m_data.motd = std::move(motd); }

	private:
		[[nodiscard]] GuildMember* FindMutable(uint64 character);

	private:
		GuildData m_data;
	};

	/// Gets the ranks of a new guild.
	[[nodiscard]] std::vector<GuildRank> GetDefaultGuildRanks();
}
