// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <map>
#include <optional>
#include <unordered_map>

namespace mmo
{
	/// Number of a room within its channel. 0 is the first room.
	using RoomId = uint32;

	/// What decides about the room of a channel member.
	struct RoomMember
	{
		uint64 character = 0;

		/// The group of the character, 0 without one.
		uint64 group = 0;
		uint8 language = 0;
	};

	/// Divides the members of a channel into rooms, so that a crowded channel stays readable. Whoever writes
	/// reaches only their own room.
	class ChannelRooms final
	{
	public:
		/// @param roomSize Most members of a room, 0 for one room without a limit.
		explicit ChannelRooms(uint32 roomSize);

	public:
		/// Finds a room for a character: the one with most of its group, then most of its language, then most
		/// members. A new room is opened only if all are full.
		/// @returns The room, which is the old one for a character that already has one.
		RoomId Add(const RoomMember& member);

		/// Puts a character into the room it had before this hub, whether it is full or not. It must not have one yet.
		void Restore(const RoomMember& member, RoomId room);

		/// Takes a character out of its room. Harmless without one.
		void Remove(uint64 character);

		/// Gets the room of a character.
		[[nodiscard]] std::optional<RoomId> Find(uint64 character) const;

		/// Gets the number of open rooms. The first one is always open.
		[[nodiscard]] size_t GetRoomCount() const { return m_rooms.size(); }

	private:
		struct Room
		{
			uint32 members = 0;
			std::unordered_map<uint64, uint32> groups;
			std::unordered_map<uint8, uint32> languages;
		};

		struct Place
		{
			RoomId room = 0;
			RoomMember member;
		};

	private:
		void Insert(const RoomMember& member, RoomId id);
		[[nodiscard]] RoomId ChooseRoom(const RoomMember& member);

	private:
		uint32 m_roomSize;
		std::map<RoomId, Room> m_rooms;
		std::unordered_map<uint64, Place> m_places;
	};
}
