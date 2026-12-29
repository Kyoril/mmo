// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "social_relations.h"

#include "services/friends/friend_messages.h"
#include "services/guilds/guild_messages.h"

namespace mmo
{
	SocialRelations::SocialRelations(MessageBus& bus)
	{
		constexpr Endpoint self = Endpoint::Service(ServiceId::Placement);
		bus.Subscribe<FriendsKnown>(self, [this](const FriendsKnown& event)
		{
			if (event.friends.empty())
			{
				m_friends.erase(event.character);
				return;
			}

			m_friends[event.character] = { event.friends.begin(), event.friends.end() };
		});
		bus.Subscribe<GuildChanged>(self, [this](const GuildChanged& event)
		{
			for (const uint64 character : event.characters)
			{
				SetGuild(character, event.guild);
			}
		});
	}

	void SocialRelations::SetGuild(const uint64 character, const uint64 guild)
	{
		if (const auto current = m_guilds.find(character); current != m_guilds.end())
		{
			const auto members = m_members.find(current->second);
			members->second.erase(character);
			if (members->second.empty())
			{
				m_members.erase(members);
			}
			m_guilds.erase(current);
		}
		if (guild != 0)
		{
			m_guilds.emplace(character, guild);
			m_members[guild].insert(character);
		}
	}

	void SocialRelations::ForEach(const uint64 character, const RelationVisitor& visit) const
	{
		const auto friends = m_friends.find(character);
		if (friends != m_friends.end())
		{
			for (const uint64 other : friends->second)
			{
				if (other != character)
				{
					visit(other, SocialRelation::Friend);
				}
			}
		}

		const auto guild = m_guilds.find(character);
		if (guild == m_guilds.end())
		{
			return;
		}
		for (const uint64 other : m_members.at(guild->second))
		{
			if (other != character && (friends == m_friends.end() || !friends->second.contains(other)))
			{
				visit(other, SocialRelation::GuildMate);
			}
		}
	}
}
