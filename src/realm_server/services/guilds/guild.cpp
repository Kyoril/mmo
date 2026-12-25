// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "guild.h"

#include "base/macros.h"
#include "game/guild_info.h"

#include <algorithm>
#include <cctype>

namespace mmo
{
	Guild::Guild(GuildData data)
		: m_data(std::move(data))
	{
	}

	const GuildMember* Guild::FindMember(const uint64 character) const
	{
		const auto it = std::find_if(m_data.members.begin(), m_data.members.end(), [character](const GuildMember& member) { return member.guid == character; });
		return it != m_data.members.end() ? &*it : nullptr;
	}

	const GuildMember* Guild::FindMember(const String& name) const
	{
		const auto it = std::find_if(m_data.members.begin(), m_data.members.end(), [&name](const GuildMember& member)
		{
			return std::equal(member.name.begin(), member.name.end(), name.begin(), name.end(),
				[](const unsigned char left, const unsigned char right) { return std::tolower(left) == std::tolower(right); });
		});
		return it != m_data.members.end() ? &*it : nullptr;
	}

	bool Guild::HasPermission(const uint64 character, const uint32 permission) const
	{
		const GuildMember* const member = FindMember(character);
		return member && RankHasPermission(member->rank, permission);
	}

	bool Guild::RankHasPermission(const uint32 rank, const uint32 permission) const
	{
		return rank < m_data.ranks.size() && (m_data.ranks[rank].permissions & permission) != 0;
	}

	uint32 Guild::GetLowestRank() const
	{
		return m_data.ranks.empty() ? 0 : static_cast<uint32>(m_data.ranks.size() - 1);
	}

	game::guild_command_result::Type Guild::CanRemove(const uint64 actor, const uint64 target) const
	{
		if (!HasPermission(actor, guild_rank_permissions::Remove))
		{
			return game::guild_command_result::NotAllowed;
		}

		const GuildMember* const member = FindMember(target);
		if (!member)
		{
			return game::guild_command_result::PlayerNotFound;
		}

		// Holds for the actor as well.
		return member->rank > FindMember(actor)->rank ? game::guild_command_result::Ok : game::guild_command_result::NotAllowed;
	}

	game::guild_command_result::Type Guild::CanChangeRank(const uint64 actor, const uint64 target, const bool promote) const
	{
		// One permission covers both directions.
		if (!HasPermission(actor, guild_rank_permissions::Promote))
		{
			return game::guild_command_result::NotAllowed;
		}

		const GuildMember* const member = FindMember(target);
		if (!member)
		{
			return game::guild_command_result::PlayerNotFound;
		}

		const uint32 actorRank = FindMember(actor)->rank;
		const bool isAllowed = promote
			? member->rank > actorRank + 1
			: member->rank > actorRank && member->rank < GetLowestRank();
		return isAllowed ? game::guild_command_result::Ok : game::guild_command_result::NotAllowed;
	}

	void Guild::Add(GuildMember member)
	{
		ASSERT(!FindMember(member.guid));
		m_data.members.push_back(std::move(member));
	}

	void Guild::Remove(const uint64 character)
	{
		std::erase_if(m_data.members, [character](const GuildMember& member) { return member.guid == character; });
	}

	void Guild::SetRank(const uint64 character, const uint32 rank)
	{
		if (GuildMember* const member = FindMutable(character))
		{
			member->rank = rank;
		}
	}

	void Guild::SetLevel(const uint64 character, const uint32 level)
	{
		if (GuildMember* const member = FindMutable(character))
		{
			member->level = level;
		}
	}

	void Guild::SetName(const uint64 character, String name)
	{
		if (GuildMember* const member = FindMutable(character))
		{
			member->name = std::move(name);
		}
	}

	GuildMember* Guild::FindMutable(const uint64 character)
	{
		return const_cast<GuildMember*>(FindMember(character));
	}

	std::vector<GuildRank> GetDefaultGuildRanks()
	{
		constexpr uint32 chat = guild_rank_permissions::ReadGuildChat | guild_rank_permissions::WriteGuildChat;
		return {
			{ "Guild Master", guild_rank_permissions::All },
			{ "Officer", guild_rank_permissions::All },
			{ "Veteran", chat },
			{ "Member", chat },
			{ "Initiate", chat } };
	}
}
