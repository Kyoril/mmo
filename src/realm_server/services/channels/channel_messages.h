// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"

#include <vector>

namespace mmo
{
	/// A channel as one of its members sees it.
	struct ChannelEntry
	{
		uint32 channel = 0;

		/// The room of the member within the channel. Never shown to a player.
		uint32 room = 0;

		/// chat_channel_flags bits.
		uint32 flags = 0;
		String name;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint32>(channel) << io::write<uint32>(room) << io::write<uint32>(flags) << io::write_dynamic_range<uint8>(name);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint32>(channel) >> io::read<uint32>(room) >> io::read<uint32>(flags) >> io::read_container<uint8>(name);
		}
	};

	/// What somebody wrote in a channel.
	struct ChannelText
	{
		uint64 sender = 0;
		String text;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(sender) << io::write_dynamic_range<uint16>(text); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(sender) >> io::read_container<uint16>(text); }
	};

	/// Writes a list whose elements can write themselves.
	template<class T>
	void WriteList(io::Writer& writer, const std::vector<T>& list)
	{
		writer << io::write<uint32>(list.size());
		for (const T& element : list)
		{
			element.Write(writer);
		}
	}

	/// Reads what WriteList wrote. Stops at the first element that is not there, whatever the length says.
	template<class T>
	[[nodiscard]] bool ReadList(io::Reader& reader, std::vector<T>& list)
	{
		uint32 size = 0;
		if (!(reader >> io::read<uint32>(size)))
		{
			return false;
		}

		list.clear();
		for (uint32 i = 0; i < size; ++i)
		{
			if (!list.emplace_back().Read(reader))
			{
				return false;
			}
		}

		return true;
	}

	/// Worker to channels: a character entered the world and joins its channels. Answered with ChannelsEntered.
	struct EnterChannels
	{
		static constexpr MessageId Id = MessageId::EnterChannels;

		uint64 character = 0;
		uint64 session = 0;

		/// The group of the character, 0 without one.
		uint64 group = 0;
		uint8 language = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint64>(group) << io::write<uint8>(language);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint64>(group) >> io::read<uint8>(language);
		}
	};

	/// Worker to channels: a character wants to join a channel. Answered with ChannelChanged.
	struct JoinChannel
	{
		static constexpr MessageId Id = MessageId::JoinChannel;

		uint64 character = 0;

		/// Upper and lower case do not count.
		String name;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read_container<uint8>(name); }
	};

	/// Worker to channels: a character leaves a channel for good. Answered with ChannelChanged if it was a member.
	struct LeaveChannel
	{
		static constexpr MessageId Id = MessageId::LeaveChannel;

		uint64 character = 0;
		uint32 channel = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint32>(channel); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint32>(channel); }
	};

	/// Worker to channels: a character writes to a channel. Ignored if it is not a member.
	struct SayInChannel
	{
		static constexpr MessageId Id = MessageId::SayInChannel;

		uint64 character = 0;
		uint32 channel = 0;
		String text;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint32>(channel) << io::write_dynamic_range<uint16>(text);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read<uint32>(channel) >> io::read_container<uint16>(text);
		}
	};

	/// Channels to worker: all channels of a character that entered the world.
	struct ChannelsEntered
	{
		static constexpr MessageId Id = MessageId::ChannelsEntered;

		uint64 character = 0;

		/// The session that entered. Another one is not meant.
		uint64 session = 0;
		std::vector<ChannelEntry> channels;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session);
			WriteList(writer, channels);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint64>(session)) && ReadList(reader, channels);
		}
	};

	/// Channels to worker: what became of joining or leaving a channel.
	struct ChannelChanged
	{
		static constexpr MessageId Id = MessageId::ChannelChanged;

		uint64 character = 0;
		uint64 session = 0;

		/// A game::channel_notify::Type. For DoesNotExist, only the name of the entry is set.
		uint8 kind = 0;
		ChannelEntry entry;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(kind);
			entry.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(kind)) && entry.Read(reader);
		}
	};

	/// Channels to worker: what was written in a room since the last time. For every member the worker has there.
	struct ChannelTexts
	{
		static constexpr MessageId Id = MessageId::ChannelTexts;

		uint32 channel = 0;
		uint32 room = 0;

		/// Oldest first.
		std::vector<ChannelText> texts;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint32>(channel) << io::write<uint32>(room);
			WriteList(writer, texts);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint32>(channel) >> io::read<uint32>(room)) && ReadList(reader, texts);
		}
	};
}
