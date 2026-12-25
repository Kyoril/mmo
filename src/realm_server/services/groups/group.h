// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/group.h"

#include <map>

namespace mmo
{
	/// Who gets what a group finds.
	struct GroupLoot
	{
		LootMethod method = loot_method::GroupLoot;

		/// Who hands out loot. 0 unless the method is MasterLoot.
		uint64 master = 0;

		/// The lowest item quality the method applies to (item_quality).
		uint8 threshold = 2;

		bool operator==(const GroupLoot&) const = default;
	};

	/// A group: its members, leader and loot rules. Has at least its leader as a member.
	class Group final
	{
	public:
		static constexpr size_t MaxMembers = 5;

	public:
		explicit Group(uint64 id, uint64 leader, String leaderName);

	public:
		[[nodiscard]] uint64 GetId() const { return m_id; }

		[[nodiscard]] uint64 GetLeader() const { return m_leader; }

		[[nodiscard]] const GroupLoot& GetLoot() const { return m_loot; }

		/// Gets the names of all members by character id.
		[[nodiscard]] const std::map<uint64, String>& GetMembers() const { return m_members; }

		[[nodiscard]] bool IsMember(const uint64 character) const { return m_members.contains(character); }

		[[nodiscard]] bool IsFull() const { return m_members.size() >= MaxMembers; }

		/// Gets a member by name, 0 if there is none. Upper and lower case count.
		[[nodiscard]] uint64 FindMember(const String& name) const;

		/// Adds a member.
		/// @returns false if the group is full or the character is a member already.
		bool Add(uint64 character, String name);

		/// Removes a member, who must not be the last one. The member with the lowest id follows a leader, and the leader
		/// follows a loot master.
		/// @returns false if the character is no member.
		bool Remove(uint64 character);

		/// @returns false if the character is no member.
		bool SetName(uint64 character, String name);

		/// @returns false if the character is no member.
		bool SetLeader(uint64 character);

		/// Changes the loot rules. With MasterLoot, the leader hands out loot if the master is no member.
		/// @returns false if there are no such rules.
		bool SetLoot(GroupLoot loot);

	private:
		uint64 m_id;
		uint64 m_leader;
		GroupLoot m_loot;
		std::map<uint64, String> m_members;
	};
}
