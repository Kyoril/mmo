// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_fixture.h"

#include "game/world_closing_notice.h"

using namespace mmo;

namespace
{
	/// Records what the sessions hear. Character 1 is in the first shard, character 2 in the second one, on another worker.
	/// Either shard has room for one more before a new one is opened.
	struct MovesFixture : PlacementServiceFixture
	{
		Received<MoveCharacter> moves;
		Received<CancelMove> cancelled;
		Received<ShardClosing> closing;
		InstanceId first;
		InstanceId second;

		explicit MovesFixture(const ShardLimits& limits = Limits(2, 2, 10))
			: PlacementServiceFixture(limits)
		{
			Record(moves);
			Record(cancelled);
			Record(closing);
			service->GetShards().OnNodeChanged(NodeB, { Alestia, Crypt, Tower }, 1000);
			first = Enter(Login(1, 11), First);
			Enter(Login(101, 111), First);
			second = Enter(Login(2, 12), Second);
			Tell(LeavePlacement{ 101, 111 }, First);
			REQUIRE(first != second);
		}

		template<class Order>
		OrderResult Command(const Order& order)
		{
			std::optional<OrderResult> result;
			bus.Request<Order>(Endpoint::Worker(First), Self, order, [&result](const std::optional<OrderResult>& answer) { result = answer; });
			Deliver();
			REQUIRE(result);
			return *result;
		}

		bool Order(const uint64 character, const uint64 session, const InstanceId& target, const WorkerId worker = First)
		{
			std::optional<MoveOrdered> result;
			size_t movesBefore = 0;
			bus.Request<OrderMove>(Endpoint::Worker(worker), Self, { character, session, target }, [&](const std::optional<MoveOrdered>& answer)
			{
				result = answer;
				movesBefore = moves.size();
			});
			Deliver();
			REQUIRE(result);
			CHECK(movesBefore == moves.size());
			return result->isMoving != 0;
		}

		OrderResult Close(const InstanceId& shard, const uint32 seconds = 60)
		{
			return Command(CloseShard{ shard.to_string(), seconds });
		}
	};
}

TEST_CASE_METHOD(MovesFixture, "A group gathers across two workers", "[placement_service][moves]")
{
	ChangeGroup(1, { 1, 2 });
	REQUIRE(moves.size() == 1);
	CHECK(moves[0].first == Second);
	const MoveCharacter move = moves[0].second;
	CHECK(move.character == 2);
	CHECK(move.session == 12);
	CHECK(move.target == first);
	CHECK(move.node == Directory().Locate(first)->node);
	CHECK(move.kind == MoveKind::WhenFree);
	Wait(5 * constants::OneSecond);
	CHECK(moves.size() == 1);

	SECTION("and arrives")
	{
		Tell(TakeReservedPlace{ 2, 12, first }, Second);
		CHECK(Directory().GetShardOf(2) == first);
		CHECK(Directory().GetReservation(2).is_nil());
		Tell(CharacterArrived{ 2, 12 }, Second);
		Wait(5 * constants::OneSecond);
		CHECK(moves.size() == 1);
		CHECK(cancelled.empty());

		// It takes part in the group rule again: the leader changes the shard, and it follows.
		REQUIRE(Order(1, 11, second));
		Tell(TakeReservedPlace{ 1, 11, second });
		Tell(CharacterArrived{ 1, 11 });
		REQUIRE(moves.size() == 3);
		CHECK(moves[2].second.character == 2);
		CHECK(moves[2].second.target == second);
	}
	SECTION("and tries again at once if there was no time")
	{
		Tell(MoveEnded{ 2, 12, move.move, 1 }, Second);
		REQUIRE(moves.size() == 2);
		CHECK(moves[1].second.move != move.move);
		CHECK(moves[1].second.target == first);

		// Late news of the first attempt.
		Tell(MoveEnded{ 2, 12, move.move, 1 }, Second);
		CHECK(moves.size() == 2);
	}
	SECTION("and tries again later if it did not work")
	{
		Tell(MoveEnded{ 2, 12, move.move, 0 }, Second);
		CHECK(moves.size() == 1);
		Wait(5 * constants::OneMinute);
		CHECK(moves.size() == 2);
	}
	SECTION("unless the member leaves the group")
	{
		ChangeGroup(1, { 1 });
		REQUIRE(cancelled.size() == 1);
		CHECK(cancelled[0].first == Second);
		CHECK(cancelled[0].second.character == 2);
		CHECK(cancelled[0].second.session == 12);
		CHECK(cancelled[0].second.move == move.move);
		CHECK(Directory().GetReservation(2).is_nil());
	}
	SECTION("and a shard that is gone gives no place")
	{
		service->GetShards().OnNodeLost(Directory().Locate(first)->node);
		Tell(TakeReservedPlace{ 2, 12, first }, Second);
		CHECK(Directory().GetShardOf(2) != first);
	}
}

TEST_CASE_METHOD(MovesFixture, "A game master is sent to a shard of its choice", "[placement_service][moves]")
{
	CHECK_FALSE(Order(1, 11, first));
	CHECK_FALSE(Order(1, 11, GenerateInstanceId()));
	CHECK_FALSE(Order(1, 10, second));
	CHECK_FALSE(Order(1, 11, second, Second));
	CHECK(moves.empty());

	REQUIRE(Order(1, 11, second));
	REQUIRE(moves.size() == 1);
	CHECK(moves[0].first == First);
	CHECK(moves[0].second.target == second);
	CHECK(moves[0].second.node == Directory().Locate(second)->node);
	CHECK(moves[0].second.kind == MoveKind::Now);

	Tell(MoveEnded{ 1, 11, moves[0].second.move, 1 });
	Wait(constants::OneMinute);
	CHECK(moves.size() == 1);
	CHECK(Directory().GetReservation(1).is_nil());
}

TEST_CASE_METHOD(MovesFixture, "Everybody in a closing shard hears of it", "[placement_service][moves]")
{
	const OrderResult result = Close(first);
	CHECK(result.isDone == 1);
	CHECK(result.seconds == 60);
	REQUIRE(closing.size() == 1);
	CHECK(closing[0].first == First);
	CHECK(closing[0].second.character == 1);
	CHECK(closing[0].second.session == 11);
	CHECK(closing[0].second.notice == game::world_closing_notice::Countdown);
	CHECK(closing[0].second.seconds == 60);

	SECTION("also who arrives later")
	{
		Wait(20 * constants::OneSecond);
		PlaceCharacter visit = Change(3, 13, Alestia);
		visit.wanted = first;
		Enter(visit, Second);
		REQUIRE(closing.size() == 2);
		CHECK(closing[1].first == Second);
		CHECK(closing[1].second.character == 3);
		CHECK(closing[1].second.notice == game::world_closing_notice::Countdown);
		CHECK(closing[1].second.seconds == 40);
	}
	SECTION("and may switch at once")
	{
		ChangeGroup(1, { 1, 3 });
		PlaceCharacter visit = Change(3, 13, Alestia);
		visit.wanted = first;
		Enter(visit, Second);
		closing.clear();

		Tell(SwitchNow{ 1, 11 });
		REQUIRE(moves.size() == 1);
		CHECK(moves[0].second.character == 1);
		CHECK(moves[0].second.kind == MoveKind::WhenFree);
		REQUIRE(closing.size() == 1);
		CHECK(closing[0].first == Second);
		CHECK(closing[0].second.notice == game::world_closing_notice::GroupSwitches);
		CHECK(closing[0].second.other == 1);

		// Asking twice changes nothing.
		Tell(SwitchNow{ 1, 11 });
		CHECK(moves.size() == 1);
		CHECK(closing.size() == 1);
	}
	SECTION("also if a switch did not work")
	{
		Tell(SwitchNow{ 1, 11 });
		REQUIRE(moves.size() == 1);
		closing.clear();
		Wait(10 * constants::OneSecond);
		Tell(MoveEnded{ 1, 11, moves[0].second.move, 0 });
		REQUIRE(closing.size() == 1);
		CHECK(closing[0].second.notice == game::world_closing_notice::SwitchFailed);
		CHECK(closing[0].second.seconds == 50);
	}
	SECTION("and goes as soon as there is another shard")
	{
		service->GetShards().OnShardClosed(second);
		Tell(SwitchNow{ 1, 11 });
		CHECK(moves.empty());
		OpenShards();
		Wait(constants::OneSecond);
		REQUIRE(moves.size() == 1);
		CHECK(moves[0].second.target != second);
	}
	SECTION("also if it stays open after all")
	{
		closing.clear();
		service->GetShards().OnNodeLost(Directory().Locate(second)->node);
		Wait(constants::OneSecond);
		REQUIRE(closing.size() == 1);
		CHECK(closing[0].second.character == 1);
		CHECK(closing[0].second.notice == game::world_closing_notice::StaysOpen);
	}
	SECTION("and is sent away in the end")
	{
		Wait(61 * constants::OneSecond);
		REQUIRE(moves.size() == 1);
		CHECK(moves[0].second.kind == MoveKind::Forced);
		Tell(MoveEnded{ 1, 11, moves[0].second.move, 0 });
		Wait(constants::OneMinute);
		REQUIRE(moves.size() > 1);
		CHECK(moves[1].second.move != moves[0].second.move);
	}
}

TEST_CASE_METHOD(MovesFixture, "Who wants to switch without a reason hears that nothing closes", "[placement_service][moves]")
{
	Tell(SwitchNow{ 1, 11 });
	CHECK(moves.empty());
	REQUIRE(closing.size() == 1);
	CHECK(closing[0].second.notice == game::world_closing_notice::Ended);
}

TEST_CASE_METHOD(MovesFixture, "Game masters see and direct the shards by message", "[placement_service][commands]")
{
	SECTION("finding one")
	{
		std::optional<ShardFound> found;
		const auto find = [&](const String& prefix)
		{
			bus.Request<FindShard>(Endpoint::Worker(First), Self, { prefix }, [&found](const std::optional<ShardFound>& answer) { found = answer; });
			Deliver();
			REQUIRE(found);
			return found->id;
		};
		CHECK(find(second.to_string()) == second);
		CHECK(found->map == Alestia);
		CHECK(found->node == Directory().Locate(second)->node);
		CHECK(find("zz").is_nil());
	}
	SECTION("listing them")
	{
		std::optional<ShardList> shards;
		bus.Request<ListShards>(Endpoint::Worker(First), Self, {}, [&shards](const std::optional<ShardList>& answer) { shards = answer; });
		std::optional<NodeList> nodes;
		bus.Request<ListNodes>(Endpoint::Worker(First), Self, {}, [&nodes](const std::optional<NodeList>& answer) { nodes = answer; });
		const InstanceId dungeon = Enter(Change(3, 13, Crypt));
		Deliver();
		REQUIRE(shards);
		REQUIRE(shards->shards.size() == 2);
		for (const ListedShard& shard : shards->shards)
		{
			CHECK((shard.id == first || shard.id == second));
			CHECK(shard.map == Alestia);
			CHECK(shard.node == Directory().Locate(shard.id)->node);
			CHECK(shard.state == static_cast<uint8>(ShardState::Open));
			CHECK(shard.players == 1);
		}
		REQUIRE(nodes);

		bus.Request<ListNodes>(Endpoint::Worker(First), Self, {}, [&nodes](const std::optional<NodeList>& answer) { nodes = answer; });
		Deliver();
		REQUIRE(nodes->nodes.size() == 2);
		CHECK(nodes->nodes[0].players + nodes->nodes[1].players == 3);
		CHECK(nodes->nodes[0].capacity == 1000);
		CHECK(nodes->nodes[0].shards + nodes->nodes[1].shards == 2);
		REQUIRE(nodes->dungeons.size() == 1);
		CHECK(nodes->dungeons[0].id == dungeon);
		CHECK(nodes->dungeons[0].map == Crypt);
		CHECK(nodes->dungeons[0].players == 1);
	}
	SECTION("closing one that does not exist")
	{
		const OrderResult result = Command(CloseShard{ "zz", 0 });
		CHECK(result.isDone == 0);
		CHECK(result.isUnknown == 1);
		CHECK_FALSE(result.refusal.empty());
	}
	SECTION("closing one with the usual countdown")
	{
		CHECK(Close(first, ConfiguredCountdown).seconds == service->GetShards().GetLimits().closeCountdown / constants::OneSecond);
	}
	SECTION("closing one at once")
	{
		const OrderResult result = Close(first, 0);
		CHECK(result.isDone == 1);
		CHECK(result.seconds == 0);
		CHECK(service->GetShards().GetShardClosingTime(first).value_or(0) == 0);

		// Closing it again is refused for another reason.
		const OrderResult again = Close(first, 0);
		CHECK(again.isDone == 0);
		CHECK(again.isUnknown == 0);
	}
	SECTION("draining one")
	{
		CHECK(Command(DrainShard{ "zz" }).isDone == 0);
		CHECK(Command(DrainShard{ first.to_string() }).isDone == 1);
		CHECK(Directory().Locate(first)->state == ShardState::Draining);
	}
	SECTION("retiring a node, and keeping it")
	{
		const NodeId node = Directory().Locate(first)->node;
		const OrderResult unknown = Command(RetireNode{ 77, 60 });
		CHECK(unknown.isDone == 0);
		CHECK(unknown.isUnknown == 1);
		CHECK_FALSE(unknown.refusal.empty());

		CHECK(Command(KeepNode{ node }).isDone == 0);
		const OrderResult result = Command(RetireNode{ node, 60 });
		CHECK(result.isDone == 1);
		CHECK(result.seconds == 60);
		const OrderResult again = Command(RetireNode{ node, 60 });
		CHECK(again.isDone == 0);
		CHECK(again.isUnknown == 0);
		CHECK(result.players >= 1);
		CHECK(Directory().IsRetiring(node));
		CHECK(Command(KeepNode{ node }).isDone == 1);
		CHECK_FALSE(Directory().IsRetiring(node));
	}
}
