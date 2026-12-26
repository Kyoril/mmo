// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "channel_messages.h"
#include "channel_rooms.h"

#include "database.h"

#include <map>
#include <set>
#include <unordered_map>

namespace mmo
{
	struct CharacterOffline;

	/// A chat channel as it is defined in the game data.
	struct ChannelDefinition
	{
		uint32 id = 0;
		String name;

		/// chat_channel_flags bits.
		uint32 flags = 0;
	};

	/// Owns the realm's chat channels: who is in which one, in which room, and what is written there.
	///
	/// Texts are collected and delivered together by Flush, so that a text for thousands of readers does not
	/// hold up everything else each time.
	class ChannelService final : public NonCopyable
	{
	public:
		/// @param definitions All channels of the game data.
		/// @param roomSize Most members of a room, 0 for no limit.
		explicit ChannelService(MessageBus& bus, AsyncChatChannelDatabase& database, const std::vector<ChannelDefinition>& definitions, uint32 roomSize);

	public:
		/// Sends the collected texts to the workers. To be called regularly.
		void Flush();

	private:
		struct Room
		{
			/// How many members each worker has here.
			std::map<WorkerId, uint32> workers;

			/// Not delivered yet.
			std::vector<ChannelText> texts;
		};

		struct Channel
		{
			ChannelDefinition definition;
			ChannelRooms rooms;

			/// Rooms with members.
			std::map<RoomId, Room> content;
		};

		struct Member
		{
			WorkerId worker = 0;
			uint64 session = 0;

			/// Identifies this entering, because a session can enter with the same character again.
			uint64 entryNumber = 0;
			uint64 group = 0;
			uint8 language = 0;
			std::set<uint32> channels;
		};

	private:
		void OnEnter(WorkerId worker, const EnterChannels& message);
		void OnStatesLoaded(uint64 character, uint64 entryNumber, const std::vector<CharacterChannelState>& states);
		void OnJoin(const JoinChannel& message);
		void OnLeave(const LeaveChannel& message);
		void OnSay(const SayInChannel& message);
		void OnOffline(const CharacterOffline& event);

		/// @param current The room it has already, because another hub has taken over.
		void AddToChannel(uint64 character, Member& member, Channel& channel, std::optional<RoomId> current = std::nullopt);
		void RemoveFromChannel(uint64 character, Member& member, Channel& channel);
		void RemoveMember(uint64 character);
		[[nodiscard]] Channel* FindByName(const String& name);
		[[nodiscard]] static ChannelEntry MakeEntry(const Channel& channel, uint64 character);
		void SendChange(uint64 character, const Member& member, uint8 kind, ChannelEntry entry);
		void StoreState(uint64 character, uint32 channel, bool isMember);

	private:
		MessageBus& m_bus;
		AsyncChatChannelDatabase& m_database;
		std::map<uint32, Channel> m_channels;
		std::unordered_map<uint64, Member> m_members;
		uint64 m_nextEntryNumber = 1;
	};
}
