// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_fixture.h"

using namespace mmo;

TEST_CASE_METHOD(PlacementServiceFixture, "A login gets its place once the shard is open", "[placement_service]")
{
	Ask(Login(1, 11));
	CHECK(answers.empty());
	REQUIRE(link.requested.size() == 1);

	OpenShards();
	REQUIRE(answers.contains(11));
	CHECK(answers[11].result == PlacementResult::Placed);
	CHECK(answers[11].node == NodeA);
	CHECK(answers[11].instance == link.requested[0].id);
	CHECK(answers[11].isVisitor == 0);
	CHECK(answers[11].isMoved == 0);
	CHECK(Directory().Find(link.requested[0].id)->players == 1);
}

TEST_CASE_METHOD(PlacementServiceFixture, "Only the newest session of a character counts", "[placement_service]")
{
	Ask(Login(1, 11), First);
	Ask(Login(1, 11 + 1), Second);
	OpenShards();
	CHECK_FALSE(answers.contains(11));
	REQUIRE(answers.contains(12));

	const InstanceId shard = answers[12].instance;
	Tell(LeavePlacement{ 1, 11 }, First);
	Tell(PlacementFailed{ 1, 11 }, First);
	CHECK(Directory().GetShardOf(1) == shard);

	// The same number means another session on another worker.
	Tell(LeavePlacement{ 1, 12 }, First);
	CHECK(Directory().GetShardOf(1) == shard);
	Tell(LeavePlacement{ 1, 12 }, Second);
	CHECK(Directory().GetShardOf(1).is_nil());
}

TEST_CASE_METHOD(TwoShardsFixture, "Nothing stays of a session that ends while its shard is created", "[placement_service]")
{
	const InstanceId first = Enter(Login(1, 11));
	Ask(Login(2, 12));
	REQUIRE(link.requested.size() == 2);
	const InstanceId second = link.requested[1].id;
	Tell(LeavePlacement{ 2, 12 });

	// The player goes on with another character at once.
	Ask(Login(3, 13));
	OpenShards();
	CHECK_FALSE(answers.contains(12));
	REQUIRE(answers.contains(13));
	CHECK(answers[13].instance == second);
	CHECK(Directory().Find(second)->players == 1);

	Tell(LeavePlacement{ 3, 13 });
	Wait(ShardLimits().emptyShardTimeout + constants::OneSecond);
	CHECK(std::find(link.closed.begin(), link.closed.end(), second) != link.closed.end());
	CHECK(Directory().Find(first)->players == 1);
}

TEST_CASE_METHOD(FullWorldFixture, "Whoever finds the world full waits for a place", "[placement_service]")
{
	Enter(Login(1, 11));
	Enter(Login(2, 12));
	Ask(Login(3, 13), Second);
	Ask(Login(4, 14), Second);
	REQUIRE(answers[13].result == PlacementResult::Queued);
	CHECK(answers[13].position == 1);
	CHECK(answers[14].position == 2);

	Tell(LeavePlacement{ 1, 11 });
	REQUIRE(queueMoved.size() == 1);
	CHECK(queueMoved[0].first == Second);
	CHECK(queueMoved[0].second.character == 3);
	CHECK(queueMoved[0].second.session == 13);
	CHECK(queueMoved[0].second.position == 0);

	Wait(5 * constants::OneSecond);
	REQUIRE(queueMoved.size() == 2);
	CHECK(queueMoved[1].second.character == 4);
	CHECK(queueMoved[1].second.position == 1);

	SECTION("and takes it with a session of its own")
	{
		Ask(Login(3, 23), Second);
		CHECK(answers[23].result == PlacementResult::Placed);
		Tell(LeaveQueue{ 3, 13 }, Second);
		CHECK(Directory().GetShardOf(3) == answers[23].instance);
	}
	SECTION("and a request of the newer session is not taken back by the older one")
	{
		Tell(LeaveQueue{ 3, 13 }, First);
		Ask(Login(4, 24), Second);
		CHECK(answers[24].position == 1);
		Tell(LeaveQueue{ 4, 14 }, Second);
		CHECK(service->GetShards().GetQueueLength(Alestia) == 1);
	}
	SECTION("or leaves it to the next one")
	{
		Tell(LeaveQueue{ 3, 13 }, Second);
		REQUIRE(queueMoved.size() == 3);
		CHECK(queueMoved[2].second.character == 4);
		CHECK(queueMoved[2].second.position == 0);
	}
}

TEST_CASE_METHOD(FullWorldFixture, "Nobody waits for a session that ended before it heard of the queue", "[placement_service]")
{
	Enter(Login(1, 11));
	Enter(Login(2, 12));
	Ask(Login(3, 13));
	REQUIRE(answers[13].result == PlacementResult::Queued);
	Tell(LeavePlacement{ 3, 13 });
	CHECK(service->GetShards().GetQueueLength(Alestia) == 0);
}

TEST_CASE_METHOD(FullWorldFixture, "Who lost the connection in the world skips the queue", "[placement_service]")
{
	Enter(Login(1, 11));
	Enter(Login(2, 12));
	const bool isLost = GENERATE(true, false);
	Tell(LeavePlacement{ 1, 11, isLost });
	Enter(Login(3, 13));

	Ask(Login(1, 21));
	CHECK(answers[21].result == (isLost ? PlacementResult::Placed : PlacementResult::Queued));
}

TEST_CASE_METHOD(TwoShardsFixture, "Placement knows the groups itself", "[placement_service]")
{
	const InstanceId first = Enter(Login(1, 11));
	const InstanceId second = Enter(Login(2, 12));
	REQUIRE(first != second);
	ChangeGroup(2, { 2, 3 });
	Enter(Login(3, 13));
	CHECK(answers[13].instance == second);
	ChangeGroup(1, { 1, 4 }, Party + 1);
	Enter(Login(4, 14));
	CHECK(answers[14].instance == first);
}

TEST_CASE_METHOD(FullWorldFixture, "A game master visits the shard it wants", "[placement_service]")
{
	const InstanceId first = Enter(Login(1, 11));
	const InstanceId second = Enter(Login(2, 12));

	PlaceCharacter request = Change(3, 13, Alestia);
	request.isGameMaster = 1;
	request.wanted = second;
	Ask(request);
	CHECK(answers[13].instance == second);
	CHECK(answers[13].isVisitor == 1);

	request.session = 23;
	request.wanted = first;
	Ask(request);
	CHECK(answers[23].instance == first);

	SECTION("unless it is gone")
	{
		request.session = 33;
		request.wanted = GenerateInstanceId();
		Ask(request);
		CHECK(answers[33].result == PlacementResult::Placed);
		CHECK((answers[33].instance == first || answers[33].instance == second));
		CHECK(answers[33].isVisitor == 0);
	}
}

TEST_CASE_METHOD(PlacementServiceFixture, "A character is told that no node hosts the map", "[placement_service]")
{
	service->GetShards().OnNodeLost(NodeA);
	Ask(Login(1, 11));
	CHECK(answers[11].result == PlacementResult::NoNode);
	Ask(Change(1, 11, Crypt));
	CHECK(answers[11].result == PlacementResult::NoNode);
}

TEST_CASE_METHOD(PlacementServiceFixture, "A place the node refused is free again", "[placement_service]")
{
	Ask(Login(1, 11));
	OpenShards();
	const InstanceId shard = answers[11].instance;
	Tell(PlacementFailed{ 1, 11 });
	CHECK(Directory().Find(shard)->players == 0);

	// The session is still there and tries again.
	Enter(Login(1, 11));
	CHECK(Directory().Find(shard)->players == 1);
}
