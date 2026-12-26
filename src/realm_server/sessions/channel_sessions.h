// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/channels/channel_messages.h"

#include <map>
#include <unordered_map>
#include <unordered_set>

namespace mmo
{
	/// Knows which characters of a worker are in which rooms of the chat channels, as the channel service
	/// told it.
	class ChannelSessions final
	{
	public:
		/// A session plays a character from now on. It has no channels until Enter.
		/// @returns False if it did already. Nothing changes then.
		bool Begin(uint64 character, uint64 session);

		/// A character is in these channels and in no others. Ignored if no session plays it.
		void Enter(uint64 character, const std::vector<ChannelEntry>& channels);

		/// A character that entered joined another channel.
		void Join(uint64 character, const ChannelEntry& channel);

		/// A character left a channel. Harmless if it was not there.
		void Leave(uint64 character, uint32 channel);

		/// A session no longer plays the character. Harmless if a newer session does.
		void Remove(uint64 character, uint64 session);

		/// Gets the channels of a character.
		[[nodiscard]] std::vector<ChannelRoom> GetChannels(uint64 character) const;

		/// Gets the characters in a room.
		[[nodiscard]] const std::unordered_set<uint64>& GetMembers(uint32 channel, uint32 room) const;

	private:
		struct Member
		{
			uint64 session = 0;

			/// Room by channel.
			std::map<uint32, uint32> channels;
		};

	private:
		void Clear(uint64 character, Member& member);

	private:
		std::unordered_map<uint64, Member> m_members;

		/// Characters by channel and room. No set is empty.
		std::map<std::pair<uint32, uint32>, std::unordered_set<uint64>> m_rooms;
	};
}
