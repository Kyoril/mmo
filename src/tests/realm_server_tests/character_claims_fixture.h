// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "catch.hpp"
#include "linked_bus_fixture.h"
#include "pending_writes.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/character_claims.h"

#include <memory>
#include <optional>

namespace mmo
{
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 20;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;
	constexpr uint64 LinkA = 7;

	/// What became of a request: 0 while it waits, Refused, or the number of the claim.
	constexpr uint64 Refused = ~0ull;

	/// The directory and two workers, each in a process of its own.
	struct HeldFixture : LinkedBusFixture
	{
		PendingWrites writes;
		PendingWrites otherWrites;
		SessionNumbers numbers;
		DirectoryService directory{ hub.bus, numbers.GetRaise() };
		CharacterClaims claims{ first.bus, writes.GetAfterWrites(), numbers.GetStoreNode() };
		CharacterClaims otherClaims{ second.bus, otherWrites.GetAfterWrites(), numbers.GetStoreNode() };

		/// Runs everything, and writes at once unless a test holds the writes back.
		void Deliver()
		{
			do
			{
				DeliverAll();
			}
			while (writes.WriteUnlessHeld() || otherWrites.WriteUnlessHeld());
		}

		std::shared_ptr<uint64> Ask(CharacterClaims& worker, const uint64 character)
		{
			const auto result = std::make_shared<uint64>(0);
			worker.Claim(character, [result](const std::optional<uint64> claim)
			{
				REQUIRE(*result == 0);
				*result = claim.value_or(Refused);
			});
			CHECK(*result == 0);
			Deliver();
			return result;
		}

		uint64 Take(const uint64 character)
		{
			const uint64 claim = *Ask(claims, character);
			REQUIRE(claim != 0);
			REQUIRE(claim != Refused);
			return claim;
		}

		/// Whether somebody else gets the character at once. It is given back then.
		bool IsFree(const uint64 character)
		{
			const auto result = Ask(otherClaims, character);
			const bool isFree = *result != 0;
			if (isFree)
			{
				otherClaims.EndUse(character, *result);
			}
			else
			{
				Pass(CharacterClaims::WaitLimit);
				CHECK(*result == Refused);
			}
			Deliver();
			return isFree;
		}

		void Pass(const GameTime time)
		{
			for (MessageBusFixture* const process : { &hub, &first, &second })
			{
				process->now += time;
				process->bus.Update();
			}
			Deliver();
		}
	};
}
