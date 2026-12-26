// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "channel_service.h"

#include "services/directory/directory_messages.h"

#include "game/chat_channel_flags.h"
#include "game/chat_channel_membership.h"
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <cctype>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Channels);

		bool IsSameName(const String& a, const String& b)
		{
			return std::equal(a.begin(), a.end(), b.begin(), b.end(),
				[](const unsigned char left, const unsigned char right) { return std::tolower(left) == std::tolower(right); });
		}
	}

	ChannelService::ChannelService(MessageBus& bus, AsyncChatChannelDatabase& database, const std::vector<ChannelDefinition>& definitions, const uint32 roomSize)
		: m_bus(bus)
		, m_database(database)
	{
		for (const ChannelDefinition& definition : definitions)
		{
			m_channels.emplace(definition.id, Channel{ definition, ChannelRooms(roomSize), {} });
		}

		bus.Handle<EnterChannels>(Self, [this](const Endpoint sender, const EnterChannels& message) { OnEnter(sender.GetWorker(), message); });
		bus.Handle<JoinChannel>(Self, [this](Endpoint, const JoinChannel& message) { OnJoin(message); });
		bus.Handle<LeaveChannel>(Self, [this](Endpoint, const LeaveChannel& message) { OnLeave(message); });
		bus.Handle<SayInChannel>(Self, [this](Endpoint, const SayInChannel& message) { OnSay(message); });
		bus.Subscribe<CharacterOffline>(Self, [this](const CharacterOffline& event) { OnOffline(event); });
	}

	void ChannelService::Flush()
	{
		for (auto& [channelId, channel] : m_channels)
		{
			for (auto& [roomId, room] : channel.content)
			{
				if (room.texts.empty())
				{
					continue;
				}

				for (const auto& [worker, members] : room.workers)
				{
					m_bus.Send(Self, Endpoint::Worker(worker), ChannelTexts{ channelId, roomId, room.texts });
				}
				room.texts.clear();
			}
		}
	}

	void ChannelService::OnEnter(const WorkerId worker, const EnterChannels& message)
	{
		RemoveMember(message.character);

		const uint64 character = message.character;
		const uint64 entryNumber = m_nextEntryNumber++;
		m_members[character] = Member{ worker, message.session, entryNumber, message.group, message.language, {} };

		if (!message.current.empty())
		{
			for (const ChannelRoom& current : message.current)
			{
				if (const auto channel = m_channels.find(current.channel); channel != m_channels.end())
				{
					AddToChannel(character, m_members.at(character), channel->second, current.room);
				}
			}
			return;
		}

		m_database.asyncRequestKeyed(character, [this, character, entryNumber](const std::optional<std::vector<CharacterChannelState>>& states)
		{
			OnStatesLoaded(character, entryNumber, states.value_or(std::vector<CharacterChannelState>{}));
		}, &IChatChannelDatabase::LoadCharacterChannelStates, character);
	}

	void ChannelService::OnStatesLoaded(const uint64 character, const uint64 entryNumber, const std::vector<CharacterChannelState>& states)
	{
		// Offline by now, or back with another login that loads for itself.
		const auto member = m_members.find(character);
		if (member == m_members.end() || member->second.entryNumber != entryNumber)
		{
			return;
		}

		std::vector<std::pair<uint32, bool>> definitions;
		for (const auto& [id, channel] : m_channels)
		{
			definitions.emplace_back(id, (channel.definition.flags & chat_channel_flags::JoinByDefault) != 0);
		}

		std::vector<std::pair<uint32, uint8>> stored;
		for (const CharacterChannelState& state : states)
		{
			stored.emplace_back(state.channelId, state.status);
		}

		for (const uint32 id : ComputeEffectiveChannelMemberships(definitions, stored))
		{
			AddToChannel(character, member->second, m_channels.at(id));
		}

		ChannelsEntered entered{ character, member->second.session, {} };
		for (const uint32 id : member->second.channels)
		{
			entered.channels.push_back(MakeEntry(m_channels.at(id), character));
		}
		m_bus.Send(Self, Endpoint::Worker(member->second.worker), std::move(entered));
	}

	void ChannelService::OnJoin(const JoinChannel& message)
	{
		const auto member = m_members.find(message.character);
		if (member == m_members.end())
		{
			return;
		}

		Channel* const channel = FindByName(message.name);
		if (!channel)
		{
			ChannelEntry unknown;
			unknown.name = message.name;
			SendChange(message.character, member->second, game::channel_notify::DoesNotExist, std::move(unknown));
			return;
		}

		if (member->second.channels.contains(channel->definition.id))
		{
			SendChange(message.character, member->second, game::channel_notify::AlreadyMember, MakeEntry(*channel, message.character));
			return;
		}

		AddToChannel(message.character, member->second, *channel);
		StoreState(message.character, channel->definition.id, true);
		SendChange(message.character, member->second, game::channel_notify::Joined, MakeEntry(*channel, message.character));
	}

	void ChannelService::OnLeave(const LeaveChannel& message)
	{
		const auto member = m_members.find(message.character);
		if (member == m_members.end() || !member->second.channels.contains(message.channel))
		{
			return;
		}

		Channel& channel = m_channels.at(message.channel);
		ChannelEntry entry = MakeEntry(channel, message.character);
		RemoveFromChannel(message.character, member->second, channel);
		StoreState(message.character, message.channel, false);
		SendChange(message.character, member->second, game::channel_notify::Left, std::move(entry));
	}

	void ChannelService::OnSay(const SayInChannel& message)
	{
		const auto channel = m_channels.find(message.channel);
		if (channel == m_channels.end())
		{
			return;
		}

		if (const std::optional<RoomId> room = channel->second.rooms.Find(message.character))
		{
			channel->second.content.at(*room).texts.push_back({ message.character, message.text });
		}
	}

	void ChannelService::OnOffline(const CharacterOffline& event)
	{
		const auto member = m_members.find(event.character);
		if (member != m_members.end() && member->second.worker == event.worker && member->second.session == event.session)
		{
			RemoveMember(event.character);
		}
	}

	void ChannelService::AddToChannel(const uint64 character, Member& member, Channel& channel, const std::optional<RoomId> current)
	{
		if (!member.channels.insert(channel.definition.id).second)
		{
			return;
		}

		const RoomMember roomMember{ character, member.group, member.language };
		if (current)
		{
			channel.rooms.Restore(roomMember, *current);
		}
		const RoomId room = current ? *current : channel.rooms.Add(roomMember);
		++channel.content[room].workers[member.worker];
	}

	void ChannelService::RemoveFromChannel(const uint64 character, Member& member, Channel& channel)
	{
		const std::optional<RoomId> roomId = channel.rooms.Find(character);
		if (!roomId)
		{
			return;
		}

		const auto room = channel.content.find(*roomId);
		if (--room->second.workers[member.worker] == 0)
		{
			room->second.workers.erase(member.worker);
		}

		// Undelivered texts go with it: the next room with this number has other members.
		if (room->second.workers.empty())
		{
			channel.content.erase(room);
		}

		channel.rooms.Remove(character);
		member.channels.erase(channel.definition.id);
	}

	void ChannelService::RemoveMember(const uint64 character)
	{
		const auto member = m_members.find(character);
		if (member == m_members.end())
		{
			return;
		}

		const std::set<uint32> channels = member->second.channels;
		for (const uint32 id : channels)
		{
			RemoveFromChannel(character, member->second, m_channels.at(id));
		}
		m_members.erase(member);
	}

	ChannelService::Channel* ChannelService::FindByName(const String& name)
	{
		const auto it = std::find_if(m_channels.begin(), m_channels.end(),
			[&name](const auto& entry) { return IsSameName(entry.second.definition.name, name); });
		return it != m_channels.end() ? &it->second : nullptr;
	}

	ChannelEntry ChannelService::MakeEntry(const Channel& channel, const uint64 character)
	{
		return { channel.definition.id, channel.rooms.Find(character).value_or(0), channel.definition.flags, channel.definition.name };
	}

	void ChannelService::SendChange(const uint64 character, const Member& member, const uint8 kind, ChannelEntry entry)
	{
		m_bus.Send(Self, Endpoint::Worker(member.worker), ChannelChanged{ character, member.session, kind, std::move(entry) });
	}

	void ChannelService::StoreState(const uint64 character, const uint32 channel, const bool isMember)
	{
		m_database.asyncRequestKeyed(character, [](bool) {}, &IChatChannelDatabase::SetCharacterChannelState, character, channel, static_cast<uint8>(isMember ? 1 : 0));
	}
}
