// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "dungeon_entrances.h"
#include "group_placement.h"
#include "placement_messages.h"
#include "shard_directory.h"

#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Knows which dungeon instance a character belongs in and where it went in. A group shares its instances, a character
	/// without one has its own. They are kept across sessions and hubs, as long as the instance exists.
	class DungeonPlaces final : public NonCopyable
	{
	public:
		struct Choice
		{
			/// Never nil, unless outside is set. May be the id of an instance that does not exist yet.
			InstanceId instance;

			/// The character goes in there whatever the rules say, and nobody gets bound by it.
			bool isVisitor = false;

			/// Set if the character logs in inside of a dungeon that is gone. It belongs here instead.
			std::optional<DungeonEntrance> outside;
		};

	public:
		/// @param directory Where everybody is. Has to outlive this object, as do the groups.
		explicit DungeonPlaces(const ShardDirectory& directory, GroupPlacement& groups, DungeonRecords& records);

	public:
		/// Takes what was stored. Has to be called before anybody gets a place.
		void Restore(const DungeonData& data);

		/// A character has its place in a dungeon since the last hub, which is not here to tell whether it is a visitor.
		void OnReturned(uint64 character);

		/// Finds the instance for a character that wants to enter a dungeon. Changes nothing.
		[[nodiscard]] Choice Choose(const PlaceCharacter& request) const;

		/// Remembers where a character entered a dungeon from outside.
		void SetEntrance(uint64 character, const DungeonEntrance& entrance);

		/// A character got a place in a dungeon. Binds its group, or the character itself without one, so that members who
		/// enter at the same moment meet.
		void OnPlaced(uint64 character, MapId map, const InstanceId& instance, bool isVisitor);

		/// A character arrived where it has its place, in a dungeon or not. If it joined a group on the way, the group shares the
		/// instance from now on, unless it has another one.
		void OnArrived(uint64 character);

		/// Forgets the instances that do not exist any more. They do not count before that either.
		void RemoveClosed();

		/// Gets the instances a character or its group has open.
		[[nodiscard]] std::map<MapId, InstanceId> GetBindings(uint64 character) const;

		/// Gets everybody who has an instance open, whether online or not.
		[[nodiscard]] std::vector<uint64> GetBound(const InstanceId& instance) const;

	private:
		/// Finds the instance the rules want a character in. Nil if there is none.
		[[nodiscard]] InstanceId FindInstance(uint64 character, MapId map) const;

		[[nodiscard]] bool Exists(const InstanceId& instance) const { return m_directory.LocateDungeon(instance).has_value(); }

	private:
		const ShardDirectory& m_directory;
		GroupPlacement& m_groups;
		DungeonRecords& m_records;
		DungeonEntrances m_entrances;

		/// The instances of characters without a group.
		std::unordered_map<uint64, std::map<MapId, InstanceId>> m_own;

		/// Who is in a dungeon as a visitor.
		std::set<uint64> m_visitors;
	};
}
