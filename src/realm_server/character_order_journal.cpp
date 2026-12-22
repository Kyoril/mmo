// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_order_journal.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	void CharacterOrderJournal::Begin(const uint64 characterGuid)
	{
		m_orders[characterGuid].clear();
	}

	void CharacterOrderJournal::Record(const uint64 characterGuid, const uint16 opCode, std::vector<char> payload)
	{
		if (const auto it = m_orders.find(characterGuid); it != m_orders.end())
		{
			it->second.push_back({ opCode, std::move(payload) });
		}
	}

	std::vector<CharacterOrderJournal::Order> CharacterOrderJournal::Take(const uint64 characterGuid, const uint32 seen)
	{
		const auto it = m_orders.find(characterGuid);
		if (it == m_orders.end())
		{
			return {};
		}

		std::vector<Order> orders = std::move(it->second);
		m_orders.erase(it);
		orders.erase(orders.begin(), orders.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(seen, orders.size())));
		return orders;
	}

	void CharacterOrderJournal::End(const uint64 characterGuid)
	{
		m_orders.erase(characterGuid);
	}
}
