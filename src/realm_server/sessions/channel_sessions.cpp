// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "channel_sessions.h"

namespace mmo
{
	bool ChannelSessions::Begin(const uint64 character, const uint64 session)
	{
		const auto [member, isNew] = m_members.try_emplace(character);
		if (!isNew && member->second.session == session)
		{
			return false;
		}

		Clear(character, member->second);
		member->second.session = session;
		return true;
	}

	void ChannelSessions::Enter(const uint64 character, const std::vector<ChannelEntry>& channels)
	{
		const auto member = m_members.find(character);
		if (member == m_members.end())
		{
			return;
		}

		Clear(character, member->second);
		for (const ChannelEntry& channel : channels)
		{
			Join(character, channel);
		}
	}

	void ChannelSessions::Join(const uint64 character, const ChannelEntry& channel)
	{
		const auto member = m_members.find(character);
		if (member == m_members.end())
		{
			return;
		}

		Leave(character, channel.channel);
		member->second.channels[channel.channel] = channel.room;
		m_rooms[{ channel.channel, channel.room }].insert(character);
	}

	void ChannelSessions::Leave(const uint64 character, const uint32 channel)
	{
		const auto member = m_members.find(character);
		if (member == m_members.end())
		{
			return;
		}

		const auto entry = member->second.channels.find(channel);
		if (entry == member->second.channels.end())
		{
			return;
		}

		const auto room = m_rooms.find({ channel, entry->second });
		room->second.erase(character);
		if (room->second.empty())
		{
			m_rooms.erase(room);
		}
		member->second.channels.erase(entry);
	}

	void ChannelSessions::Remove(const uint64 character, const uint64 session)
	{
		const auto member = m_members.find(character);
		if (member == m_members.end() || member->second.session != session)
		{
			return;
		}

		Clear(character, member->second);
		m_members.erase(member);
	}

	void ChannelSessions::Clear(const uint64 character, Member& member)
	{
		while (!member.channels.empty())
		{
			Leave(character, member.channels.begin()->first);
		}
	}

	const std::unordered_set<uint64>& ChannelSessions::GetMembers(const uint32 channel, const uint32 room) const
	{
		static const std::unordered_set<uint64> nobody;
		const auto it = m_rooms.find({ channel, room });
		return it != m_rooms.end() ? it->second : nobody;
	}

	std::vector<ChannelRoom> ChannelSessions::GetChannels(const uint64 character) const
	{
		std::vector<ChannelRoom> channels;
		if (const auto member = m_members.find(character); member != m_members.end())
		{
			for (const auto& [channel, room] : member->second.channels)
			{
				channels.push_back({ channel, room });
			}
		}
		return channels;
	}
}
