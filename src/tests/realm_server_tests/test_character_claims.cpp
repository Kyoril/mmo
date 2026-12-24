// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A character that logs in again while its previous world node still saves it would be loaded with
// old data, and the late save of the previous node would then overwrite the new session. A character
// that is never given back could not log in at all.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/character_claims.h"

#include <memory>

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 20;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;

	/// What became of a request: 0 while it waits, Refused, or the number of the claim.
	constexpr uint64 Refused = ~0ull;

	struct HeldFixture : MessageBusFixture
	{
		DirectoryService directory{ bus };
		CharacterClaims claims{ bus, LocalWorker };
		CharacterClaims otherClaims{ bus, OtherWorker };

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
			now += time;
			bus.Update();
			Deliver();
		}
	};
}

TEST_CASE_METHOD(HeldFixture, "A character is given back when neither a session nor a node has it", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	CHECK_FALSE(IsFree(Anna));

	SECTION("never sent to a node")
	{
		claims.EndUse(Anna, claim);
	}
	SECTION("the session goes first")
	{
		claims.SetNode(Anna, NodeA);
		claims.EndUse(Anna, claim);
		CHECK_FALSE(IsFree(Anna));
		CHECK(claims.GetNode(Anna) == NodeA);
		CHECK(claims.RemoveNode(Anna, NodeA));
	}
	SECTION("the node goes first")
	{
		claims.SetNode(Anna, NodeA);
		CHECK(claims.RemoveNode(Anna, NodeA));
		CHECK_FALSE(IsFree(Anna));
		claims.EndUse(Anna, claim);
	}

	CHECK(IsFree(Anna));
	CHECK_FALSE(claims.GetNode(Anna));

	// Again changes nothing for the next one.
	const uint64 next = Take(Anna);
	CHECK(next != claim);
	claims.EndUse(Anna, claim);
	CHECK_FALSE(claims.RemoveNode(Anna, NodeA));
	CHECK_FALSE(IsFree(Anna));
}

TEST_CASE_METHOD(HeldFixture, "Only the node that has the character can remove it", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	claims.SetNode(Anna, NodeA);
	claims.SetNode(Anna, NodeB);
	claims.EndUse(Anna, claim);

	CHECK_FALSE(claims.RemoveNode(Anna, NodeA));
	claims.RemoveNode(NodeA);
	CHECK(claims.GetNode(Anna) == NodeB);
	CHECK_FALSE(IsFree(Anna));

	CHECK(claims.RemoveNode(Anna, NodeB));
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(HeldFixture, "A lost node has no characters any more", "[character_claims]")
{
	const uint64 anna = Take(Anna);
	claims.SetNode(Anna, NodeA);
	claims.EndUse(Anna, anna);
	const uint64 berta = Take(Berta);
	claims.SetNode(Berta, NodeA);

	claims.RemoveNode(NodeA);
	CHECK(IsFree(Anna));

	// Her session is still there and may go on elsewhere.
	CHECK_FALSE(claims.GetNode(Berta));
	CHECK_FALSE(IsFree(Berta));
	claims.EndUse(Berta, berta);
	CHECK(IsFree(Berta));
}

TEST_CASE_METHOD(HeldFixture, "The next session of the same worker waits for the node", "[character_claims]")
{
	const uint64 first = Take(Anna);
	claims.SetNode(Anna, NodeA);
	const auto second = Ask(claims, Anna);
	claims.EndUse(Anna, first);
	Deliver();
	CHECK(*second == 0);

	claims.RemoveNode(Anna, NodeA);
	Deliver();
	REQUIRE(*second > first);
	REQUIRE(*second != Refused);
	claims.EndUse(Anna, *second);
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(HeldFixture, "Waiting for a character ends", "[character_claims]")
{
	const uint64 first = Take(Anna);
	const auto second = Ask(claims, Anna);
	Pass(CharacterClaims::WaitLimit - 1);
	CHECK(*second == 0);
	Pass(1);
	CHECK(*second == Refused);

	// It does not get the character after all.
	claims.EndUse(Anna, first);
	CHECK(IsFree(Anna));
}
