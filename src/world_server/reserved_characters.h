// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "prepared_characters.h"

#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/reservation_lifetime.h"
#include "base/typedefs.h"
#include "game/game.h"
#include "realm_link/worker_id.h"

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace mmo
{
	/// Characters that may come to this node soon. They still play elsewhere, maybe even in another
	/// shard of this node: all this node has is the ticket their clients connect with in advance.
	class ReservedCharacters final
	{
	public:
		static constexpr GameTime LifetimeMs = auth::ReservationLifetimeMs;

		struct Reservation
		{
			uint64 characterGuid { 0 };
			NodeTicket ticket;
			InstanceId instanceId;

			/// Keeps the world instance open.
			std::shared_ptr<void> hold;
			GameTime expiresAt { 0 };

			/// Who asked for it and hears what becomes of it.
			WorkerId worker { 0 };
		};

	public:
		/// Adds a reservation for a character.
		/// @returns The one it replaces, if there was one.
		std::optional<Reservation> Add(uint64 characterGuid, const NodeTicket& ticket, const InstanceId& instanceId, std::shared_ptr<void> hold, GameTime now, WorkerId worker);

		/// Finds the reservation a valid ticket is for.
		[[nodiscard]] const Reservation* FindByTicket(uint64 ticketId, GameTime now) const;

		/// Ends a reservation.
		/// @returns It, or nothing if the character has none with that ticket.
		std::optional<Reservation> Take(uint64 characterGuid, uint64 ticketId);

		/// Ends the reservations that are too old.
		[[nodiscard]] std::vector<Reservation> TakeExpired(GameTime now);

		/// Ends the reservations of a worker.
		[[nodiscard]] std::vector<Reservation> TakeOf(WorkerId worker);

		/// Ends all reservations.
		[[nodiscard]] std::vector<Reservation> TakeAll() { return TakeExpired(std::numeric_limits<GameTime>::max()); }

	private:
		template<class Predicate>
		[[nodiscard]] std::vector<Reservation> TakeIf(Predicate isTaken);

	private:
		/// By character.
		std::map<uint64, Reservation> m_reservations;
	};
}
