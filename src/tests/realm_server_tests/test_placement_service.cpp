// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_fixture.h"

#include "game/shutdown_countdown.h"
#include "realm_server/services/directory/directory_messages.h"
#include "realm_server/services/operations/operations_messages.h"

#include "game_protocol/game_protocol.h"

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

TEST_CASE_METHOD(FullWorldFixture, "Who lost the connection need not wait in line, also after a failed attempt to come back", "[placement_service]")
{
	Enter(Login(1, 11));
	Tell(LeavePlacement{ 1, 11, 1 });

	SECTION("because no node was there")
	{
		service->GetShards().OnNodeLost(NodeA);
		Ask(Login(1, 21));
		REQUIRE(answers.contains(21));
		CHECK(answers[21].result == PlacementResult::NoNode);
		Tell(LeavePlacement{ 1, 21 });
		service->GetShards().OnNodeChanged(NodeA, { Alestia, Crypt, Tower }, 1000);
	}
	SECTION("because it took too long")
	{
		Ask(Login(1, 21));
		Tell(LeavePlacement{ 1, 21 });
	}

	Enter(Login(2, 12));
	Enter(Login(3, 13));
	Ask(Login(4, 14));
	REQUIRE(answers[14].result == PlacementResult::Queued);

	Ask(Login(1, 31));
	OpenShards();
	REQUIRE(answers[31].result == PlacementResult::Placed);
	Tell(CharacterArrived{ 1, 31 });

	// Once it is back, it is like everybody else.
	Tell(LeavePlacement{ 1, 31 });
	Ask(Login(1, 41));
	CHECK(answers[41].result == PlacementResult::Queued);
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

TEST_CASE_METHOD(FullWorldFixture, "Who is in the game already and game masters do not wait", "[placement_service]")
{
	Enter(Login(1, 11));
	Enter(Login(2, 12));
	Ask(Change(3, 13, Alestia));
	CHECK(answers[13].result == PlacementResult::Placed);

	PlaceCharacter request = Login(4, 14);
	request.isGameMaster = 1;
	Ask(request);
	CHECK(answers[14].result == PlacementResult::Placed);
}

TEST_CASE_METHOD(FullWorldFixture, "A member hears why it is not with its group", "[placement_service]")
{
	const InstanceId first = Enter(Login(1, 11));
	const InstanceId second = Enter(Login(2, 12));
	ChangeGroup(1, { 1, 3 });
	Tell(LeavePlacement{ 2, 12 });
	Enter(Login(3, 13));
	CHECK(answers[13].isGroupFull == 1);
	CHECK(answers[13].isGroupRulePaused == 0);

	for (const InstanceId& shard : { first, second, first })
	{
		PlaceCharacter visit = Change(3, 13, Alestia);
		visit.wanted = shard;
		Enter(visit);
	}
	Ask(Change(3, 13, Alestia));
	CHECK(answers[13].isGroupRulePaused == 1);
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

TEST_CASE_METHOD(FullWorldFixture, "The characters of a lost worker lost their connection", "[placement_service]")
{
	Enter(Login(1, 11), Second);
	Enter(Login(2, 11));
	Ask(Login(3, 13), Second);
	Ask(Login(4, 14));
	CHECK(answers[13].result == PlacementResult::Queued);
	CHECK(answers[14].position == 2);

	bus.Publish(Endpoint::Service(ServiceId::Directory), WorkerGone{ Second });
	Deliver();
	CHECK(Directory().GetShardOf(1).is_nil());
	CHECK_FALSE(Directory().GetShardOf(2).is_nil());

	// The one after the lost one is next, and who was in the world comes back without a queue.
	service->GetShards().Update();
	Deliver();
	Ask(Login(1, 21));
	CHECK(answers[21].result == PlacementResult::Placed);
	Ask(Login(5, 15));
	CHECK(answers[15].position == 1);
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

namespace
{
	/// Character 1 of the first worker leads a group with 2 and 3 of the second one.
	struct ResetFixture : PlacementServiceFixture
	{
		Received<InstancesReset> resets;

		ResetFixture()
		{
			Record(resets);
			ChangeGroup(1, { 1, 2, 3 });
			Enter(Login(1, 11), First);
			Enter(Login(2, 12), Second);
			Enter(Login(3, 13), Second);
		}

		/// Asks for a reset and gets what everybody hears.
		std::map<uint64, std::pair<uint8, MapId>> Reset(const uint64 character, const uint64 session, const WorkerId worker = First)
		{
			resets.clear();
			Tell(ResetInstances{ character, session }, worker);

			std::map<uint64, std::pair<uint8, MapId>> heard;
			for (const auto& [receiver, message] : resets)
			{
				for (const uint64 recipient : message.recipients)
				{
					CHECK(receiver == (recipient == 1 ? First : Second));
					CHECK(heard.emplace(recipient, std::make_pair(message.result, message.map)).second);
				}
			}
			return heard;
		}
	};

	using Heard = std::map<uint64, std::pair<uint8, MapId>>;
	namespace result = game::instance_reset_result;
}

TEST_CASE_METHOD(ResetFixture, "A leader gets the group a new dungeon instance", "[placement_service]")
{
	const InstanceId old = Enter(Change(2, 12, Crypt), Second);
	Enter(Change(2, 12, Alestia), Second);

	CHECK(Reset(1, 11) == Heard{ { 1, { result::Success, Crypt } }, { 2, { result::Success, Crypt } }, { 3, { result::Success, Crypt } } });
	CHECK(link.closed == std::vector<InstanceId>{ old });
	CHECK(Reset(1, 11) == Heard{ { 1, { result::NothingToReset, 0 } } });

	const InstanceId next = Enter(Change(3, 13, Crypt), Second);
	CHECK(next != old);
	CHECK(Enter(Change(1, 11, Crypt)) == next);
}

TEST_CASE_METHOD(ResetFixture, "Only the leader resets, from outside, and with nobody inside", "[placement_service]")
{
	const InstanceId instance = Enter(Change(2, 12, Crypt), Second);
	CHECK(Reset(3, 13, Second)[3].first == result::NotGroupLeader);

	// Whoever is on the way counts.
	Ask(Change(3, 13, Crypt), Second);
	const Heard blocked{ { 1, { result::PlayersInside, Crypt } }, { 2, { result::BlockedByYou, Crypt } }, { 3, { result::BlockedByYou, Crypt } } };
	CHECK(Reset(1, 11) == blocked);

	Enter(Change(1, 11, Crypt));
	CHECK(Reset(1, 11) == Heard{ { 1, { result::PlayersInside, Crypt } } });
	CHECK(link.closed.empty());

	// Who logged out does not hear anything.
	Enter(Change(1, 11, Alestia));
	Enter(Change(2, 12, Alestia), Second);
	Tell(LeavePlacement{ 3, 13 }, Second);
	CHECK(Reset(1, 11) == Heard{ { 1, { result::Success, Crypt } }, { 2, { result::Success, Crypt } } });
	CHECK(link.closed == std::vector<InstanceId>{ instance });
}

TEST_CASE_METHOD(ResetFixture, "A visitor blocks the reset of a dungeon", "[placement_service]")
{
	Enter(Login(4, 14), Second);
	const InstanceId instance = Enter(Change(2, 12, Crypt), Second);
	PlaceCharacter visit = Change(4, 14, Crypt);
	visit.wanted = instance;
	CHECK(Enter(visit, Second) == instance);
	CHECK(answers[14].isVisitor == 1);
	Enter(Change(2, 12, Alestia), Second);
	CHECK(Reset(1, 11) == Heard{ { 1, { result::PlayersInside, Crypt } }, { 4, { result::BlockedByYou, Crypt } } });
	CHECK(Reset(4, 14, Second)[4].first == result::PlayersInside);
}

TEST_CASE_METHOD(PlacementServiceFixture, "A login into a dungeon that is gone lands at its entrance", "[placement_service]")
{
	const InstanceId outside = Enter(Login(1, 11));
	PlaceCharacter request = Change(1, 11, Crypt);
	request.hasEntrance = 1;
	request.entrance = { Alestia, 1.0f, 2.0f, 3.0f, 1.5f };
	const InstanceId instance = Enter(request);
	Tell(LeavePlacement{ 1, 11 });

	SECTION("")
	{
		service->GetShards().OnShardClosed(instance);
		Ask(Login(1, 21, Crypt));
		const CharacterPlaced& placed = answers[21];
		CHECK(placed.result == PlacementResult::Placed);
		CHECK(placed.instance == outside);
		CHECK(placed.isMoved == 1);
		CHECK(placed.place.map == Alestia);
		CHECK(placed.place.x == 1.0f);
		CHECK(placed.place.y == 2.0f);
		CHECK(placed.place.z == 3.0f);
		CHECK(placed.place.facing == 1.5f);
	}
	SECTION("and in the dungeon if it still runs")
	{
		Ask(Login(1, 21, Crypt));
		CHECK(answers[21].instance == instance);
		CHECK(answers[21].isMoved == 0);
	}
	SECTION("unless its group is in another one by now")
	{
		ChangeGroup(2, { 1, 2 });
		Enter(Change(2, 12, Crypt));
		Ask(Login(1, 21, Crypt));
		CHECK(answers[21].isMoved == 1);
	}
	SECTION("after a connection was lost outside, the way back is still known")
	{
		Enter(Login(1, 21));
		Tell(LeavePlacement{ 1, 21, 1 });
		Enter(Login(1, 31));
		CHECK(Enter(Change(1, 31, Crypt)) == instance);
	}
}

TEST_CASE_METHOD(PlacementServiceFixture, "A group gets one instance on one node", "[placement_service]")
{
	service->GetShards().OnNodeChanged(NodeB, { Alestia, Crypt }, 1000);
	ChangeGroup(1, { 1, 2, 3, 4 });
	Ask(Change(1, 11, Crypt));
	for (const uint64 member : { 2, 3, 4 })
	{
		Ask(Change(member, 10 + member, Crypt));
		CHECK(answers[10 + member].node == answers[11].node);
		CHECK(answers[10 + member].instance == answers[11].instance);
	}
}

TEST_CASE_METHOD(PlacementServiceFixture, "A dungeon ends with its node, also for who is on the way", "[placement_service]")
{
	ChangeGroup(1, { 1, 2 });
	Enter(Login(1, 11));
	Ask(Change(1, 11, Crypt));
	const InstanceId lost = answers[11].instance;
	service->GetShards().OnNodeLost(NodeA);
	service->GetShards().OnNodeChanged(NodeB, { Alestia, Crypt }, 1000);
	Ask(Change(2, 12, Crypt));
	CHECK(answers[12].node == NodeB);
	CHECK(answers[12].instance != lost);
}

TEST_CASE("Shards are not merged while the realm is about to end", "[placement_service]")
{
	PlacementServiceFixture f(PlacementServiceFixture::Limits(2, 10, 20));
	for (uint64 character = 1; character <= 11; ++character)
	{
		f.Enter(PlacementServiceFixture::Login(character, character));
	}
	for (uint64 character = 1; character <= 6; ++character)
	{
		f.Tell(LeavePlacement{ character, character, 0 });
	}
	REQUIRE(f.Directory().List().size() == 2);
	const auto isMerging = [&f]()
	{
		const std::vector<ShardInfo> shards = f.Directory().List();
		return shards.size() < 2 || std::any_of(shards.begin(), shards.end(), [](const ShardInfo& shard) { return shard.state != ShardState::Open; });
	};
	const auto announce = [&f](const uint32 seconds)
	{
		f.bus.Publish(Endpoint::Service(ServiceId::Operations), ShutdownAnnounced{ seconds });
		f.Deliver();
	};

	announce(3600);
	f.Wait(ShardLimits().mergeAfter + constants::OneMinute);
	CHECK_FALSE(isMerging());

	announce(ShutdownCountdownCancelled);
	f.Wait(ShardLimits().mergeAfter + constants::OneMinute);
	CHECK(isMerging());
}

namespace
{
	struct HoldServiceFixture : TwoShardsFixture
	{
		/// By session: 1 if a place is held, 0 if not, nothing without an answer.
		std::map<uint64, uint8> held;

		void Hold(const uint64 character, const uint64 session, const MapId map, const InstanceId& wanted = {}, const WorkerId worker = First)
		{
			HoldPlace request;
			request.character = character;
			request.session = session;
			request.map = map;
			request.locale = static_cast<uint8>(LocaleIndex::deDE);
			request.wanted = wanted;
			held.erase(session);
			bus.Request<HoldPlace>(Endpoint::Worker(worker), Self, request, [this, session](const std::optional<PlaceHeld>& answer)
			{
				if (answer)
				{
					held[session] = answer->isHeld;
				}
			}, PlacementLimit);
			Deliver();
		}
	};
}

TEST_CASE_METHOD(HoldServiceFixture, "A session holds a place and gives it back", "[placement_service]")
{
	const InstanceId outside = Enter(Login(2, 12));
	const InstanceId dungeon = Enter(Login(1, 11, Crypt));

	Hold(1, 11, Alestia);
	OpenShards();
	REQUIRE(held.contains(11));
	CHECK(held[11] == 1);
	const InstanceId target = Directory().GetReservation(1);
	CHECK_FALSE(target.is_nil());
	CHECK(target != outside);
	CHECK(Directory().GetDungeonOf(1) == dungeon);

	SECTION("only with its own session")
	{
		Tell(DropHeldPlace{ 1, 11 }, Second);
		Tell(DropHeldPlace{ 1, 10 });
		CHECK(Directory().GetReservation(1) == target);
		Tell(DropHeldPlace{ 1, 11 });
		CHECK(Directory().GetReservation(1).is_nil());
	}
	SECTION("and takes it")
	{
		Ask(Change(1, 11, Alestia));
		CHECK(answers[11].instance == target);
	}
}

TEST_CASE_METHOD(HoldServiceFixture, "An older session holds nothing", "[placement_service]")
{
	Enter(Login(1, 11, Crypt));
	Hold(1, 10, Alestia);
	CHECK(held.at(10) == 0);
	Hold(1, 11, Alestia, {}, Second);
	CHECK(held.at(11) == 0);
	CHECK(Directory().GetReservation(1).is_nil());
	CHECK(link.requested.empty());
}

TEST_CASE_METHOD(HoldServiceFixture, "A dungeon only needs a node", "[placement_service]")
{
	const InstanceId home = Enter(Login(1, 11));
	Hold(1, 11, Crypt);
	CHECK(held.at(11) == 1);
	CHECK(Directory().GetShardOf(1) == home);
	CHECK(Directory().Describe().dungeons.empty());

	Hold(1, 11, 77);
	CHECK(held.at(11) == 0);

	// A retiring node takes no new dungeons, but whoever has one there may go back in.
	const InstanceId dungeon = Enter(Login(2, 12, Tower));
	service->GetShards().OnNodeChanged(NodeB, { Alestia }, 1000);
	service->GetShards().OnNodeChanged(NodeA, { Alestia, Tower }, 1000);
	ChangeGroup(2, { 1, 2 });
	Hold(1, 11, Crypt);
	CHECK(held.at(11) == 0);
	service->GetShards().OnNodeChanged(NodeA, { Alestia }, 1000);
	Hold(1, 11, Tower);
	CHECK(held.at(11) == 1);
	Hold(1, 11, Tower, dungeon);
	CHECK(held.at(11) == 1);
}

TEST_CASE_METHOD(HoldServiceFixture, "A wanted instance is held, or the rules decide", "[placement_service]")
{
	const InstanceId first = Enter(Login(1, 11));
	const InstanceId second = Enter(Login(2, 12));
	REQUIRE(first != second);
	Enter(Login(3, 13, Crypt));

	const InstanceId wanted = GENERATE(0, 1) == 0 ? first : second;
	Hold(3, 13, Alestia, wanted);
	CHECK(held.at(13) == 1);
	CHECK(Directory().GetReservation(3) == wanted);

	Hold(3, 13, Alestia, GenerateInstanceId());
	CHECK(held.at(13) == 1);
	const InstanceId chosen = Directory().GetReservation(3);
	CHECK((chosen == first || chosen == second));
}
