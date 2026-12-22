// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "prepared_characters.h"

#include <utility>

namespace mmo
{
	void PreparedCharacters::Add(const uint64 characterGuid, const NodeTicket& ticket, Action spawn, const GameTime now)
	{
		m_characters[characterGuid] = Entry{ ticket, std::move(spawn), {}, now + TicketLifetimeMs };
	}

	bool PreparedCharacters::Defer(const uint64 characterGuid, Action action)
	{
		const auto it = m_characters.find(characterGuid);
		if (it == m_characters.end())
		{
			return false;
		}

		it->second.deferred.push_back(std::move(action));
		return true;
	}

	std::optional<uint64> PreparedCharacters::FindByTicket(const uint64 ticketId, const GameTime now) const
	{
		for (const auto& [guid, entry] : m_characters)
		{
			if (entry.ticket.id == ticketId)
			{
				return now < entry.expiresAt ? std::optional(guid) : std::nullopt;
			}
		}
		return std::nullopt;
	}

	const game::NodeKey* PreparedCharacters::GetTicketKey(const uint64 characterGuid) const
	{
		const auto it = m_characters.find(characterGuid);
		return it == m_characters.end() ? nullptr : &it->second.ticket.key;
	}

	bool PreparedCharacters::Redeem(const uint64 characterGuid)
	{
		// Taken out first: spawning and the actions may look the character up or remove it.
		auto node = m_characters.extract(characterGuid);
		if (!node)
		{
			return false;
		}

		const Entry entry = std::move(node.mapped());
		entry.spawn();
		for (const Action& action : entry.deferred)
		{
			action();
		}
		return true;
	}

	bool PreparedCharacters::Remove(const uint64 characterGuid)
	{
		return m_characters.erase(characterGuid) > 0;
	}

	std::vector<uint64> PreparedCharacters::GetExpired(const GameTime now) const
	{
		std::vector<uint64> expired;
		for (const auto& [guid, entry] : m_characters)
		{
			if (now >= entry.expiresAt)
			{
				expired.push_back(guid);
			}
		}
		return expired;
	}

	std::vector<uint64> PreparedCharacters::GetCharacterGuids() const
	{
		std::vector<uint64> guids;
		for (const auto& [guid, entry] : m_characters)
		{
			guids.push_back(guid);
		}
		return guids;
	}
}
