// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "services/groups/group_messages.h"
#include "dungeon_records.h"
#include "shard_service.h"

#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// What placement knows about groups, as the group service told it: who is to meet in one shard, and which dungeons
	/// a group has open.
	class GroupPlacement final : public NonCopyable
	{
	public:
		struct KnownGroup
		{
			uint64 leader = 0;
			std::vector<uint64> members;

			/// The dungeons the group has open.
			std::map<MapId, InstanceId> bindings;
		};

	public:
		explicit GroupPlacement(MessageBus& bus, ShardService& shards, DungeonRecords& records);

	public:
		/// A group had a dungeon open at the last start. The group service tells who is in it.
		void Restore(uint64 group, MapId map, const InstanceId& instance);

		/// A character arrived on a map. Its group gathers, also if nobody of it was in the world before.
		void OnArrived(uint64 character);

		/// Gets the group of a character, or nullptr if it is in none.
		[[nodiscard]] const KnownGroup* FindGroupOf(uint64 character) const;

		/// Gets the group of a character, 0 if it is in none.
		[[nodiscard]] uint64 GetGroup(uint64 character) const;

		/// Gets the dungeon the group of a character has open on a map. Nil if there is none.
		[[nodiscard]] InstanceId FindBinding(uint64 character, MapId map) const;

		/// Binds the group of a character to a dungeon, instead of any other on this map.
		/// @returns false if the character is in no group.
		bool Bind(uint64 character, MapId map, const InstanceId& instance);

		/// Gets all dungeons the group of a character has open.
		[[nodiscard]] std::map<MapId, InstanceId> GetBindings(uint64 character) const;

		/// Gets the members of every group that has a dungeon open.
		[[nodiscard]] std::vector<uint64> GetBound(const InstanceId& instance) const;

		/// Forgets the dungeons that are closed, and those of groups that do not exist any more.
		void RemoveBindings(const std::function<bool(const InstanceId& instance)>& isClosed);

	private:
		void OnGroupChanged(const GroupChanged& event);

	private:
		ShardService& m_shards;
		DungeonRecords& m_records;
		std::unordered_map<uint64, KnownGroup> m_groups;

		/// The group of every character that is in one.
		std::unordered_map<uint64, uint64> m_groupOf;
	};
}
