// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Which world node keeps what for whom. If a node is forgotten here, a player loses what it kept; if it is waited for in vain, the
// character cannot log in.

#include "catch.hpp"

#include "realm_server/services/directory/kept_characters.h"

using namespace mmo;

namespace
{
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 20;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;
	constexpr WorkerId Lost = 1;
	constexpr WorkerId Other = 2;
}

TEST_CASE("A link is settled when its node has reported it", "[kept_characters]")
{
	KeptCharacters kept;

	// Nobody has to report a link that never was, or of a node that is not there.
	CHECK(kept.IsSettled(Lost));
	CHECK(kept.IsSettled(Lost, NodeA, 1));

	kept.OnLinked(NodeA, Lost, 1);
	kept.OnLinked(NodeB, Lost, 2);
	kept.OnLinked(NodeA, Other, 3);
	CHECK_FALSE(kept.IsSettled(Lost));
	CHECK_FALSE(kept.IsSettled(Lost, NodeA, 1));

	SECTION("each node for itself")
	{
		kept.OnReport(NodeA, Lost, 1, {});
		CHECK(kept.IsSettled(Lost, NodeA, 1));
		CHECK_FALSE(kept.IsSettled(Lost, NodeB, 2));
		CHECK_FALSE(kept.IsSettled(Lost));
		kept.OnReport(NodeB, Lost, 2, {});
		CHECK(kept.IsSettled(Lost));
		CHECK_FALSE(kept.IsSettled(Other));
	}
	SECTION("by the number of the link, not by the worker")
	{
		// The worker has noticed first, and there is a new link already.
		kept.OnLinked(NodeA, Lost, 4);
		CHECK_FALSE(kept.IsSettled(Lost, NodeA, 1));
		kept.OnReport(NodeA, Lost, 1, {});
		CHECK(kept.IsSettled(Lost, NodeA, 1));
		CHECK_FALSE(kept.IsSettled(Lost, NodeA, 4));

		// An older one says nothing about it.
		kept.OnReport(NodeA, Lost, 1, {});
		CHECK_FALSE(kept.IsSettled(Lost, NodeA, 4));
		kept.OnReport(NodeA, Lost, 4, {});
		CHECK(kept.IsSettled(Lost, NodeA, 4));
		kept.OnLinked(NodeA, Lost, 5);
		CHECK(kept.IsSettled(Lost, NodeA, 4));
		CHECK_FALSE(kept.IsSettled(Lost, NodeA, 5));
	}
	SECTION("a node that is gone has nothing to report")
	{
		kept.OnReport(NodeA, Lost, 1, { { Anna, { 5, 1 } } });
		kept.OnReport(NodeB, Lost, 2, { { Anna, { 5, 2 } } });
		kept.OnNodeLost(NodeA);
		CHECK(kept.IsSettled(Other));
		CHECK(kept.Get(Anna) == std::vector<NodeStay>{ { { 5, 2 }, NodeB } });
		kept.OnNodeLost(NodeB);
		CHECK_FALSE(kept.GetNext(Anna));
	}
}

TEST_CASE("What a character did first is written first", "[kept_characters]")
{
	KeptCharacters kept;
	kept.OnReport(NodeA, Lost, 1, { { Anna, { 5, 3 } }, { Berta, { 1, 1 } } });
	kept.OnReport(NodeB, Lost, 2, { { Anna, { 5, 2 } } });
	kept.OnReport(NodeB, Lost, 2, { { Anna, { 5, 2 } } });

	const NodeStay first{ { 5, 2 }, NodeB };
	const NodeStay second{ { 5, 3 }, NodeA };
	CHECK(kept.Get(Anna) == std::vector<NodeStay>{ first, second });
	CHECK(kept.GetNext(Anna) == first);
	kept.Remove(Anna, { { 5, 2 }, NodeA });
	CHECK(kept.GetNext(Anna) == first);
	kept.Remove(Anna, first);
	CHECK(kept.GetNext(Anna) == second);
	kept.Remove(Anna, second);
	CHECK_FALSE(kept.GetNext(Anna));
	CHECK(kept.GetNext(Berta) == NodeStay{ { 1, 1 }, NodeA });
}
