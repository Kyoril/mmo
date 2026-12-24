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
				if (event.guild == 0)
				{
					m_guilds.erase(character);
				}
				else
				{
					m_guilds[character] = event.guild;
				}
			}
		});
	}

	SocialRelation SocialRelations::Get(const uint64 character, const uint64 other) const
	{
		if (const auto friends = m_friends.find(character); friends != m_friends.end() && friends->second.contains(other))
		{
			return SocialRelation::Friend;
		}

		const auto guild = m_guilds.find(character);
		const auto otherGuild = m_guilds.find(other);
		return guild != m_guilds.end() && otherGuild != m_guilds.end() && guild->second == otherGuild->second ? SocialRelation::GuildMate : SocialRelation::None;
	}
}
