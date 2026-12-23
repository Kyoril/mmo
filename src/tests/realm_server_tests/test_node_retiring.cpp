// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "closing_fixture.h"

using namespace mmo;

namespace
{
	using Reason = RetireRefusal::Reason;

	/// One map with a single shard, as production runs it.
	struct RetireFixture : ClosingFixture
	{
		std::vector<NodeId> empty;
		NodeId node = 0;
		NodeId other = 0;

		explicit RetireFixture(const uint32 softLimit = 10, const uint32 maxShards = 1)
			: ClosingFixture(softLimit, maxShards)
		{
			service->nodeEmpty.connect([this](const NodeId id) { empty.push_back(id); });
		}

		void OpenOneShard()
		{
			Login(1);
			a = link.requested[0].id;
			service->OnShardOpened(a);
			service->OnEntered(1);
			SetNodes(link.requested[0].node);
		}

		void SetNodes(const NodeId retiring)
		{
			node = retiring;
			other = node == NodeA ? NodeB : NodeA;
		}

		RetirePlan Retire(const GameTime countdown = 10 * Minute)
		{
			const auto result = service->RetireNode(node, countdown);
			REQUIRE(std::holds_alternative<RetirePlan>(result));
			return std::get<RetirePlan>(result);
		}

		RetireRefusal Refusal(const NodeId id)
		{
			const auto result = service->RetireNode(id, 10 * Minute);
			REQUIRE(std::holds_alternative<RetireRefusal>(result));
			return std::get<RetireRefusal>(result);
		}

		ShardState State(const InstanceId& id) const { return service->GetDirectory().Locate(id)->state; }
		bool IsRetiring(const NodeId id) const { return service->GetDirectory().IsRetiring(id); }
	};
}

TEST_CASE("the only shard of a retiring node gets a replacement before anybody is told", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();

	const RetirePlan plan = f.Retire();
	CHECK(plan.newShards == 1);
	CHECK(plan.players == 1);
	REQUIRE(f.link.requested.size() == 2);
	CHECK(f.link.requested[1].node == f.other);
	const InstanceId replacement = f.link.requested[1].id;

	f.Wait(5 * Second);
	CHECK(f.notices.empty());
	CHECK(f.State(f.a) == ShardState::Open);

	// Who logs in meanwhile goes to where everybody still is.
	f.Login(2);
	CHECK(f.LoginShard(2) == f.a);
	f.service->OnEntered(2);

	f.service->OnShardOpened(replacement);
	f.Wait(Second);
	CHECK(f.Count(1, Kind::Countdown) == 1);
	CHECK(f.Count(2, Kind::Countdown) == 1);
	CHECK(f.Held(1) == replacement);
	CHECK(f.Held(2) == replacement);
	CHECK(f.link.requested.size() == 2);

	f.Login(3);
	CHECK(f.LoginShard(3) == replacement);
	CHECK(f.empty.empty());
}

TEST_CASE("a retiring node is reported once when nobody and nothing is left", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	f.service->OnInstanceCountChanged(f.node, 2);
	f.Retire();
	f.service->OnShardOpened(f.link.requested[1].id);
	f.Wait(Second);
	f.Arrive(1);
	f.Wait(2 * Second);
	REQUIRE_FALSE(f.link.closed.empty());
	CHECK(f.link.closed[0] == f.a);

	f.service->OnShardClosed(f.a);
	f.Wait(2 * Second);
	// A dungeon is still running.
	CHECK(f.empty.empty());

	f.service->OnInstanceCountChanged(f.node, 0);
	f.Wait(3 * Second);
	CHECK(f.empty == std::vector<NodeId>{ f.node });

	// It comes back as an ordinary node.
	f.service->OnNodeLost(f.node);
	f.service->OnNodeChanged(f.node, { Alestia, Crypt }, 1000);
	f.Wait(2 * Second);
	CHECK_FALSE(f.IsRetiring(f.node));
	CHECK(f.empty.size() == 1);
}

TEST_CASE("an empty shard of a retiring node needs no replacement", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	f.service->OnLeft(1, false);

	CHECK(f.Retire().newShards == 0);
	f.Wait(Second);
	REQUIRE(f.link.closed.size() == 1);
	f.service->OnShardClosed(f.a);
	f.Wait(Second);
	CHECK(f.empty == std::vector<NodeId>{ f.node });

	f.Login(2);
	REQUIRE(f.link.requested.size() == 2);
	CHECK(f.link.requested[1].node == f.other);
}

TEST_CASE("dungeons on a retiring node are finished, new ones open elsewhere", "[node_retiring]")
{
	RetireFixture f;
	f.SetNodes(NodeA);
	REQUIRE(f.service->PlaceInDungeon(1, Crypt, GenerateInstanceId(), NodeA) == NodeA);
	f.service->OnInstanceCountChanged(NodeA, 1);
	f.Retire();

	CHECK(f.service->PlaceInDungeon(2, Crypt, GenerateInstanceId(), NodeA) == NodeA);
	for (uint64 guid = 10; guid < 20; ++guid)
	{
		CHECK(f.service->PlaceInDungeon(guid, Crypt, GenerateInstanceId(), std::nullopt) == NodeB);
	}
	f.Wait(Second);
	CHECK(f.empty.empty());
	CHECK(f.notices.empty());
}

TEST_CASE("a node that is needed does not retire", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	CHECK(f.Refusal(77).reason == Reason::UnknownNode);

	f.service->OnNodeChanged(f.other, { Alestia }, 1000);
	const RetireRefusal refusal = f.Refusal(f.node);
	CHECK(refusal.reason == Reason::NoOtherHost);
	CHECK(refusal.mapId == Crypt);
	CHECK(DescribeRefusal(refusal) == "No other node hosts map 1");
	CHECK_FALSE(f.IsRetiring(f.node));
	CHECK(f.link.requested.size() == 1);

	f.service->OnNodeChanged(f.other, { Alestia, Crypt }, 1000);
	f.Retire();
	CHECK(f.Refusal(f.node).reason == Reason::AlreadyRetiring);
	// The other one is the last that stays.
	CHECK(f.Refusal(f.other).reason == Reason::NoOtherHost);
}

TEST_CASE("a node whose players do not fit elsewhere does not retire", "[node_retiring]")
{
	RetireFixture f(3, 2);
	f.OpenTwoShards();
	f.Put({ 1, 2, 3 }, f.a);
	f.Put({ 4, 5 }, f.b);
	f.SetNodes(f.link.requested[0].node);

	// Two shards elsewhere are allowed, but the node carries only one player more.
	f.service->OnNodeChanged(f.other, { Alestia, Crypt }, 3);
	const RetireRefusal refusal = f.Refusal(f.node);
	CHECK(refusal.reason == Reason::NoRoom);
	CHECK(refusal.missingPlaces == 2);
	CHECK(DescribeRefusal(refusal) == "2 places are missing on the other nodes");
	CHECK(f.link.requested.size() == 2);
	CHECK(f.Held(1).is_nil());

	f.service->OnNodeChanged(f.other, { Alestia, Crypt }, 100);
	CHECK(f.Retire().newShards == 1);
}

TEST_CASE("players of a retiring node fill the shards that are there first", "[node_retiring]")
{
	RetireFixture f(5, 2);
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 4, 5 }, f.b);
	f.SetNodes(f.link.requested[0].node);

	CHECK(f.Retire().newShards == 0);
	CHECK(f.link.requested.size() == 2);
	CHECK(f.Count(1, Kind::Countdown) == 1);
	CHECK(f.Held(1) == f.b);
	CHECK(f.Held(2) == f.b);
}

TEST_CASE("nobody notices when a replacement does not open", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	f.Retire();
	f.service->OnShardFailed(f.link.requested[1].id);
	f.Wait(3 * Second);

	CHECK_FALSE(f.IsRetiring(f.node));
	CHECK(f.notices.empty());
	CHECK(f.State(f.a) == ShardState::Open);
	CHECK(f.link.requested.size() == 2);
	CHECK(f.empty.empty());
}

TEST_CASE("retiring can be called off", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	CHECK_FALSE(f.service->CancelRetiring(f.node));

	SECTION("before the countdown the replacement closes again")
	{
		f.Retire();
		const InstanceId replacement = f.link.requested[1].id;
		CHECK(f.service->CancelRetiring(f.node));
		f.service->OnShardOpened(replacement);
		f.Wait(2 * Second);
		CHECK(f.notices.empty());
		REQUIRE_FALSE(f.link.closed.empty());
		CHECK(f.link.closed[0] == replacement);
		CHECK(f.State(f.a) == ShardState::Open);
	}

	SECTION("a running countdown is finished, but the node stays")
	{
		f.Retire();
		f.service->OnShardOpened(f.link.requested[1].id);
		f.Wait(Second);
		CHECK(f.service->CancelRetiring(f.node));
		CHECK(f.service->GetClosingTime(1));
		f.Arrive(1);
		f.service->OnShardClosed(f.a);
		f.Wait(2 * Second);
		CHECK(f.empty.empty());
	}

	SECTION("not any more when the node was told to shut down")
	{
		f.service->OnLeft(1, false);
		f.Retire();
		f.service->OnShardClosed(f.a);
		f.Wait(Second);
		REQUIRE(f.empty.size() == 1);
		CHECK_FALSE(f.service->CancelRetiring(f.node));
	}
}

TEST_CASE("a retiring node is needed again when the others are lost", "[node_retiring]")
{
	RetireFixture f;
	f.OpenOneShard();
	f.Retire();
	f.service->OnShardOpened(f.link.requested[1].id);
	f.Wait(Second);
	REQUIRE(f.service->GetClosingTime(1));

	f.service->OnNodeLost(f.other);
	CHECK_FALSE(f.IsRetiring(f.node));
	f.Login(2);
	CHECK(f.LoginShard(2) == f.a);
	CHECK(f.State(f.a) == ShardState::Open);
	CHECK(f.Count(1, Kind::Reopened) == 1);
}

TEST_CASE("a group on a retiring node stays together", "[node_retiring]")
{
	RetireFixture f(4, 3);
	f.OpenShards(3);
	// The third shard is on the node of the first or the second one.
	f.SetNodes(f.link.requested[2].node);
	const InstanceId first = f.link.requested[0].node == f.node ? f.a : f.b;
	f.Put({ 1, 2, 7 }, first);
	f.Put({ 3, 8 }, f.c);
	f.service->ReconcileGroup(9, 1, { 1, 2, 3 });
	f.Retire();
	for (const RecordingShardLink::Order& order : f.link.requested)
	{
		f.service->OnShardOpened(order.id);
	}
	f.Wait(Second);

	REQUIRE_FALSE(f.Held(1).is_nil());
	CHECK(f.service->GetDirectory().Locate(f.Held(1))->node == f.other);
	CHECK(f.Held(2) == f.Held(1));
	CHECK(f.Held(3) == f.Held(1));
	CHECK_FALSE(f.Held(8).is_nil());
}
