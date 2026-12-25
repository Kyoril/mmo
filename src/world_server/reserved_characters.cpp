// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "reserved_characters.h"

#include <utility>

namespace mmo
{
	std::optional<ReservedCharacters::Reservation> ReservedCharacters::Add(const uint64 characterGuid, const NodeTicket& ticket,
		const InstanceId& instanceId, std::shared_ptr<void> hold, const GameTime now, const WorkerId worker)
	{
		std::optional<Reservation> replaced;
		if (const auto it = m_reservations.find(characterGuid); it != m_reservations.end())
		{
			replaced = std::move(it->second);
		}

		m_reservations[characterGuid] = Reservation{ characterGuid, ticket, instanceId, std::move(hold), now + LifetimeMs, worker };
		return replaced;
	}

	const ReservedCharacters::Reservation* ReservedCharacters::FindByTicket(const uint64 ticketId, const GameTime now) const
	{
		for (const auto& [guid, reservation] : m_reservations)
		{
			if (reservation.ticket.id == ticketId)
			{
				return now < reservation.expiresAt ? &reservation : nullptr;
			}
		}
		return nullptr;
	}

	std::optional<ReservedCharacters::Reservation> ReservedCharacters::Take(const uint64 characterGuid, const uint64 ticketId)
	{
		const auto it = m_reservations.find(characterGuid);
		if (it == m_reservations.end() || it->second.ticket.id != ticketId)
		{
			return std::nullopt;
		}

		std::optional<Reservation> taken = std::move(it->second);
		m_reservations.erase(it);
		return taken;
	}

	template<class Predicate>
	std::vector<ReservedCharacters::Reservation> ReservedCharacters::TakeIf(Predicate isTaken)
	{
		std::vector<Reservation> taken;
		for (auto it = m_reservations.begin(); it != m_reservations.end();)
		{
			if (isTaken(it->second))
			{
				taken.push_back(std::move(it->second));
				it = m_reservations.erase(it);
			}
			else
			{
				++it;
			}
		}
		return taken;
	}

	std::vector<ReservedCharacters::Reservation> ReservedCharacters::TakeExpired(const GameTime now)
	{
		return TakeIf([now](const Reservation& reservation) { return now >= reservation.expiresAt; });
	}

	std::vector<ReservedCharacters::Reservation> ReservedCharacters::TakeOf(const WorkerId worker)
	{
		return TakeIf([worker](const Reservation& reservation) { return reservation.worker == worker; });
	}
}
