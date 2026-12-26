// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A character that logs in again while its previous world node still saves it would be loaded with
// old data, and the late save of the previous node would then overwrite the new session. A character
// that is never given back could not log in at all.

#include "catch.hpp"
#include "linked_bus_fixture.h"
#include "pending_writes.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/character_claims.h"
#include "realm_server/sessions/player_manager.h"
#include "realm_server/sessions/realm_state.h"

#include <memory>

using namespace mmo;

namespace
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

TEST_CASE_METHOD(HeldFixture, "The session number is known as long as the character is held", "[character_claims]")
{
	numbers.numbers[Anna] = 4;
	CHECK_FALSE(claims.GetSession(Anna));
	const uint64 claim = Take(Anna);
	CHECK(claims.GetSession(Anna) == 5);

	// What the node still saves belongs to the session that is over.
	claims.SetNode(Anna, NodeA);
	claims.EndUse(Anna, claim);
	CHECK(claims.GetSession(Anna) == 5);
	claims.RemoveNode(Anna, NodeA);
	CHECK_FALSE(claims.GetSession(Anna));
}

TEST_CASE_METHOD(HeldFixture, "Every node a character is sent to gets a higher stay", "[character_claims]")
{
	Take(Anna);
	Take(Berta);
	CHECK(claims.SetNode(Anna, NodeA) == CharacterStay{ 1, 1 });
	CHECK(claims.SetNode(Anna, NodeB) == CharacterStay{ 1, 2 });
	CHECK(claims.RemoveNode(Anna, NodeB));
	CHECK(claims.SetNode(Anna, NodeB) == CharacterStay{ 1, 3 });
	CHECK(claims.SetNode(Berta, NodeA) == CharacterStay{ 1, 1 });
}

TEST_CASE_METHOD(HeldFixture, "Only the node that has the character can remove it", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	claims.SetNode(Anna, NodeA);
	claims.SetNode(Anna, NodeB);
	claims.EndUse(Anna, claim);

	CHECK_FALSE(claims.RemoveNode(Anna, NodeA));
	claims.OnNodeLost(NodeA, LinkA);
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

	claims.OnNodeLost(NodeA, LinkA);
	CHECK(IsFree(Anna));

	// Her session is still there and may go on elsewhere.
	CHECK_FALSE(claims.GetNode(Berta));
	CHECK_FALSE(IsFree(Berta));
	claims.EndUse(Berta, berta);
	CHECK(IsFree(Berta));
}

TEST_CASE_METHOD(HeldFixture, "The next session of the same worker waits for the node", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	claims.SetNode(Anna, NodeA);
	const auto second = Ask(claims, Anna);
	claims.EndUse(Anna, claim);
	Deliver();
	CHECK(*second == 0);

	claims.RemoveNode(Anna, NodeA);
	Deliver();
	REQUIRE(*second > claim);
	REQUIRE(*second != Refused);
	claims.EndUse(Anna, *second);
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(HeldFixture, "Waiting for a character ends", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	const auto second = Ask(claims, Anna);
	Pass(CharacterClaims::WaitLimit - 1);
	CHECK(*second == 0);
	Pass(1);
	CHECK(*second == Refused);

	// It does not get the character after all.
	claims.EndUse(Anna, claim);
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(HeldFixture, "A character is given back when its data is written", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	writes.isHeld = true;

	SECTION("Neither another worker nor this one gets it before")
	{
		const auto elsewhere = Ask(otherClaims, Anna);
		const auto here = Ask(claims, Anna);
		claims.EndUse(Anna, claim);
		Deliver();
		CHECK(*elsewhere == 0);
		CHECK(*here == 0);
		CHECK(writes.GetKeys() == std::vector<uint64>{ Anna });

		writes.Write();
		Deliver();
		REQUIRE(*elsewhere != 0);
		REQUIRE(*elsewhere != Refused);
		CHECK(*here == 0);
		otherClaims.EndUse(Anna, *elsewhere);
		Deliver();
		CHECK(*here != 0);
		CHECK(*here != Refused);
	}

	SECTION("Once, even if the node is lost together with the session")
	{
		claims.SetNode(Anna, NodeA);
		claims.OnNodeLost(NodeA, LinkA);
		claims.EndUse(Anna, claim);
		claims.EndUse(Anna, claim);
		claims.OnNodeLost(NodeA, LinkA);
		CHECK(writes.GetKeys() == std::vector<uint64>{ Anna });
	}

	SECTION("A refused request has written nothing")
	{
		const auto refused = Ask(claims, Anna);
		Pass(CharacterClaims::WaitLimit);
		REQUIRE(*refused == Refused);
		CHECK(writes.GetKeys().empty());

		// It is out of the way of the next one.
		const auto next = Ask(otherClaims, Anna);
		claims.EndUse(Anna, claim);
		writes.Write();
		Deliver();
		CHECK(*next != 0);
		CHECK(*next != Refused);
	}
}

TEST_CASE_METHOD(HeldFixture, "A character that was on a lost node is free when the node has said what it keeps", "[character_claims]")
{
	directory.GetClaims().OnNodeLinked(NodeA, LocalWorker, LinkA);
	std::vector<NodeId> writing;
	directory.GetClaims().writeKept.connect([&writing](const NodeId node, const KeptStay&, uint64) { writing.push_back(node); });
	const uint64 claim = Take(Anna);
	const CharacterStay stay = claims.SetNode(Anna, NodeA);

	SECTION("unless it went on elsewhere")
	{
		claims.OnNodeLost(NodeA, LinkA);
		claims.SetNode(Anna, NodeB);
		claims.RemoveNode(Anna, NodeB);
		claims.EndUse(Anna, claim);
		CHECK(IsFree(Anna));
	}
	SECTION("and that is written")
	{
		claims.OnNodeLost(NodeA, LinkA);
		claims.EndUse(Anna, claim);
		const auto next = Ask(otherClaims, Anna);
		CHECK(*next == 0);
		directory.GetClaims().OnWorkerLinkLost(NodeA, { LocalWorker, LinkA, { { Anna, stay } } });
		Deliver();
		CHECK(writing == std::vector<NodeId>{ NodeA });
		CHECK(*next == 0);
		directory.GetClaims().OnKeptWritten(NodeA, { Anna, stay });
		Deliver();
		CHECK(*next != 0);
		CHECK(*next != Refused);
	}
}

TEST_CASE("The next session of an account opens when the data of the last one is written", "[character_claims]")
{
	static constexpr uint64 Account = 7;
	MessageBusFixture messages;
	PendingWrites writes;
	const RealmState realmState{ []() { return 0; }, []() { return 0; } };
	PlayerManager playerManager{ 10, realmState, messages.bus, writes.GetAfterWrites() };
	std::vector<uint64> closed;
	messages.bus.Handle<CloseSession>(Endpoint::Service(ServiceId::Directory), [&closed](Endpoint, const CloseSession& message)
	{
		CHECK(message.account == Account);
		closed.push_back(message.connection);
	});

	CHECK(playerManager.AreSessionsClosed());
	playerManager.CloseSession(Account, 3);
	messages.Deliver();
	CHECK(closed.empty());
	CHECK_FALSE(playerManager.AreSessionsClosed());
	CHECK(writes.GetKeys() == std::vector<uint64>{ Account });
	writes.Write();
	messages.Deliver();
	CHECK(closed == std::vector<uint64>{ 3 });
	CHECK(playerManager.AreSessionsClosed());
}

TEST_CASE_METHOD(HeldFixture, "A worker may end when the last character is written", "[character_claims]")
{
	CHECK(claims.IsEmpty());
	const std::shared_ptr<uint64> claim = Ask(claims, Anna);
	CHECK_FALSE(claims.IsEmpty());
	claims.SetNode(Anna, NodeA);
	claims.EndUse(Anna, *claim);
	CHECK_FALSE(claims.IsEmpty());

	// The node has saved it, but the database has not.
	writes.isHeld = true;
	claims.RemoveNode(Anna, NodeA);
	Deliver();
	CHECK_FALSE(claims.IsEmpty());
	writes.isHeld = false;
	Deliver();
	CHECK(claims.IsEmpty());

	// A character that is still asked for could be granted at any moment.
	claims.Claim(Anna, [](std::optional<uint64>) {});
	CHECK_FALSE(claims.IsEmpty());
}

TEST_CASE_METHOD(HeldFixture, "A claim that is lost with the hub leaves nothing behind", "[character_claims]")
{
	const auto result = std::make_shared<uint64>(0);
	const auto ask = [this, result]()
	{
		claims.Claim(Anna, [result](const std::optional<uint64> claim) { *result = claim.value_or(Refused); });
	};

	SECTION("on its way")
	{
		ask();
		first.bus.RemoveHubRoute();
	}
	SECTION("asked for afterwards")
	{
		first.bus.RemoveHubRoute();
		ask();
	}
	CHECK_FALSE(claims.IsEmpty());

	// At once, not after the usual time: a shutdown waits for it.
	Deliver();
	CHECK(*result == Refused);
	CHECK(claims.IsEmpty());
	CHECK_FALSE(claims.GetSession(Anna));
}

TEST_CASE_METHOD(HeldFixture, "The database knows on which node a character is", "[character_claims]")
{
	const uint64 claim = Take(Anna);
	numbers.nodes[Anna] = 0;
	claims.SetNode(Anna, NodeA);
	CHECK(numbers.nodes[Anna] == NodeA);
	claims.SetNode(Anna, NodeB);
	CHECK(numbers.nodes[Anna] == NodeB);

	SECTION("until it has left in order")
	{
		claims.EndUse(Anna, claim);
		CHECK(numbers.nodes[Anna] == NodeB);
		writes.isHeld = true;
		claims.RemoveNode(Anna, NodeB);
		CHECK(numbers.nodes[Anna] == 0);
	}
	SECTION("also if the link to it is lost")
	{
		claims.OnNodeLost(NodeB, LinkA);
		claims.EndUse(Anna, claim);
		Deliver();
		CHECK(numbers.nodes[Anna] == NodeB);
	}
}

namespace
{
	/// The hub is replaced while the first worker has characters.
	struct NextHubFixture : HeldFixture
	{
		MessageBusFixture next;
		TestRoute toNext;
		TestRoute fromNext;
		DirectoryService nextDirectory{ next.bus, numbers.GetRaise(), numbers.GetFindNode() };

		/// The next hub and the first worker, and nobody else.
		void DeliverNext()
		{
			do
			{
				while (!first.queue.empty() || !next.queue.empty() || !toNext.packets.empty() || !fromNext.packets.empty())
				{
					toNext.DeliverTo(next.bus);
					next.Deliver();
					fromNext.DeliverTo(first.bus);
					first.Deliver();
				}
			}
			while (writes.WriteUnlessHeld());
		}

		void ReplaceHub()
		{
			first.bus.RemoveHubRoute();
			firstToHub.packets.clear();
		}

		void Adopt()
		{
			next.bus.SetHub();
			next.bus.AddWorkerRoute(First, fromNext);
			nextDirectory.GetClaims().Gather();
			first.bus.SetHubRoute(toNext);
			claims.Report();
		}

		void Open()
		{
			nextDirectory.GetClaims().Open();
			first.bus.SetServicesOpen(true);
			DeliverNext();
		}

		bool IsFreeAtNext(const uint64 character)
		{
			bool isGranted = false;
			nextDirectory.GetClaims().Claim(character, Second, 1, [&isGranted](const std::optional<uint64> session) { isGranted = session.has_value(); });
			nextDirectory.GetClaims().Release(character, Second, 1);
			return isGranted;
		}
	};
}

TEST_CASE_METHOD(NextHubFixture, "The next hub knows which characters a worker has", "[character_claims]")
{
	const uint64 anna = Take(Anna);
	const uint64 berta = Take(Berta);
	ReplaceHub();

	SECTION("those it has")
	{
		Adopt();
		DeliverNext();
		Open();
		CHECK_FALSE(IsFreeAtNext(Anna));
		CHECK_FALSE(IsFreeAtNext(Berta));
		claims.EndUse(Anna, anna);
		DeliverNext();
		CHECK(IsFreeAtNext(Anna));
	}
	SECTION("not one it gave back in vain")
	{
		claims.EndUse(Anna, anna);
		DeliverNext();
		Adopt();
		DeliverNext();
		Open();
		CHECK(IsFreeAtNext(Anna));
		CHECK_FALSE(IsFreeAtNext(Berta));
	}
	SECTION("also one that is still being written")
	{
		writes.isHeld = true;
		claims.EndUse(Anna, anna);
		Adopt();
		DeliverNext();
		Open();
		CHECK_FALSE(IsFreeAtNext(Anna));
		writes.isHeld = false;
		DeliverNext();
		CHECK(IsFreeAtNext(Anna));
	}
	SECTION("and that one of them left right after the report")
	{
		Adopt();
		claims.EndUse(Berta, berta);
		DeliverNext();
		Open();
		CHECK(IsFreeAtNext(Berta));
		CHECK_FALSE(IsFreeAtNext(Anna));
	}
}
