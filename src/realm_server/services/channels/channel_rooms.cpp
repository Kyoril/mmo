// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "channel_rooms.h"

#include "base/macros.h"

#include <tuple>

namespace mmo
{
	namespace
	{
		template<class Key>
		uint32 GetCount(const std::unordered_map<Key, uint32>& counts, const Key key)
		{
			const auto it = counts.find(key);
			return it != counts.end() ? it->second : 0;
		}

		template<class Key>
		void Decrease(std::unordered_map<Key, uint32>& counts, const Key key)
		{
			if (const auto it = counts.find(key); it != counts.end() && --it->second == 0)
			{
				counts.erase(it);
			}
		}
	}

	ChannelRooms::ChannelRooms(const uint32 roomSize)
		: m_roomSize(roomSize)
	{
		m_rooms[0];
	}

	RoomId ChannelRooms::Add(const RoomMember& member)
	{
		if (const std::optional<RoomId> room = Find(member.character))
		{
			return *room;
		}

		const RoomId id = ChooseRoom(member);
		Insert(member, id);
		return id;
	}

	void ChannelRooms::Insert(const RoomMember& member, const RoomId id)
	{
		Room& room = m_rooms[id];
		++room.members;
		++room.languages[member.language];
		if (member.group != 0)
		{
			++room.groups[member.group];
		}

		m_places[member.character] = { id, member };
	}

	void ChannelRooms::Restore(const RoomMember& member, const RoomId room)
	{
		ASSERT(!Find(member.character));
		Insert(member, room);
	}

	void ChannelRooms::Remove(const uint64 character)
	{
		const auto place = m_places.find(character);
		if (place == m_places.end())
		{
			return;
		}

		const auto room = m_rooms.find(place->second.room);
		--room->second.members;
		Decrease(room->second.languages, place->second.member.language);
		Decrease(room->second.groups, place->second.member.group);
		if (room->second.members == 0 && room->first != 0)
		{
			m_rooms.erase(room);
		}

		m_places.erase(place);
	}

	std::optional<RoomId> ChannelRooms::Find(const uint64 character) const
	{
		const auto it = m_places.find(character);
		return it != m_places.end() ? std::optional(it->second.room) : std::nullopt;
	}

	RoomId ChannelRooms::ChooseRoom(const RoomMember& member)
	{
		std::optional<RoomId> best;
		std::tuple<uint32, uint32, uint32> bestScore;
		RoomId firstFree = 0;
		for (const auto& [id, room] : m_rooms)
		{
			// Rooms are sorted, so the first gap is the lowest free number.
			if (id == firstFree)
			{
				++firstFree;
			}

			if (m_roomSize != 0 && room.members >= m_roomSize)
			{
				continue;
			}

			// Nobody counts for group 0, so it needs no special case.
			const std::tuple score{ GetCount(room.groups, member.group), GetCount(room.languages, member.language), room.members };
			if (!best || score > bestScore)
			{
				best = id;
				bestScore = score;
			}
		}

		return best.value_or(firstFree);
	}
}
