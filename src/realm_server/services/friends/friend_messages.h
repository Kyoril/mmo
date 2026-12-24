// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

#include <vector>

namespace mmo
{
	/// Answer of the friend service to OpenFriendList.
	struct FriendListOpened
	{
		static constexpr MessageId Id = MessageId::FriendListOpened;

		/// Empty if the list could not be loaded.
		std::vector<uint64> friends;

		void Write(io::Writer& writer) const { WriteList(writer, friends); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, friends); }
	};

	/// Request to the friend service: a character is logging in, load its friend list. The list stays open until
	/// the session is offline or sends CloseFriendList.
	struct OpenFriendList
	{
		static constexpr MessageId Id = MessageId::OpenFriendList;
		using Answer = FriendListOpened;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to friends: the login that opened this list did not go on.
	struct CloseFriendList
	{
		static constexpr MessageId Id = MessageId::CloseFriendList;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to friends: a character wants somebody on its list. Answered with FriendResult.
	struct AddFriend
	{
		static constexpr MessageId Id = MessageId::AddFriend;

		uint64 character = 0;

		/// Upper and lower case do not count.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to friends: a character takes somebody off its list. Answered with FriendResult.
	struct RemoveFriend
	{
		static constexpr MessageId Id = MessageId::RemoveFriend;

		uint64 character = 0;

		/// As it is on the list.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to friends: a character wants to see its list. Answered with FriendList.
	struct AskFriendList
	{
		static constexpr MessageId Id = MessageId::AskFriendList;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Somebody on a friend list.
	struct FriendEntry
	{
		uint64 character = 0;
		String name;
		uint32 level = 0;
		uint32 raceId = 0;
		uint32 classId = 0;
		uint8 isOnline = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name) << io::write<uint32>(level)
				<< io::write<uint32>(raceId) << io::write<uint32>(classId) << io::write<uint8>(isOnline);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name) >> io::read<uint32>(level)
				>> io::read<uint32>(raceId) >> io::read<uint32>(classId) >> io::read<uint8>(isOnline);
		}
	};

	/// Friends to worker: show this list to the character.
	struct FriendList
	{
		static constexpr MessageId Id = MessageId::FriendList;

		uint64 character = 0;

		/// By name.
		std::vector<FriendEntry> friends;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character);
			WriteList(writer, friends);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(character)) && ReadList(reader, friends); }
	};

	/// Friends to worker: what became of adding or removing a friend.
	struct FriendResult
	{
		static constexpr MessageId Id = MessageId::FriendResult;

		uint64 character = 0;

		/// A game::friend_command_result::Type.
		uint8 result = 0;

		/// The name as the character wrote it.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(result) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(result) >> io::read_container<uint8>(name); }
	};

	/// Friends to worker: a character came online or went offline. For these of the worker's characters.
	struct FriendStatus
	{
		static constexpr MessageId Id = MessageId::FriendStatus;

		uint64 character = 0;
		uint8 isOnline = 0;
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint8>(isOnline);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(character) >> io::read<uint8>(isOnline)) && ReadList(reader, recipients); }
	};

	/// Event of the friend service: who is on the list of a character that is logging in or online. Empty as well
	/// when the character is gone.
	struct FriendsKnown
	{
		static constexpr MessageId Id = MessageId::FriendsKnown;

		uint64 character = 0;
		std::vector<uint64> friends;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character);
			WriteList(writer, friends);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(character)) && ReadList(reader, friends); }
	};
}
