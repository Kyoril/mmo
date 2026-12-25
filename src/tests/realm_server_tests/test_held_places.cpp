// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Before a character leaves its map it has to be sure of a place on the next one: a world node that has let it go does not
// take it back. A place that is held and forgotten would keep others out, and one that is lost on the way would throw the
// player out of the game.

#include "closing_fixture.h"

using namespace mmo;

namespace
{
	/// Characters on the map Crypt who want to go to Alestia, which has two shards.
	struct HoldFixture : ClosingFixture
	{
		std::map<uint64, bool> held;
		std::map<uint64, InstanceId> placed;

		explicit HoldFixture(const uint32 softLimit = 1) : ClosingFixture(softLimit)
		{
			OpenTwoShards();
			link.requested.clear();
		}

		static PlacementRequest To(const uint64 guid, const MapId map, const uint64 leader = 0, std::vector<uint64> members = {})
		{
			PlacementRequest request = Request(guid);
			request.mapId = map;
			request.groupLeader = leader;
			request.groupMembers = std::move(members);
			return request;
		}

		void Hold(const PlacementRequest& request)
		{
			held.erase(request.characterGuid);
			service->HoldInGame(request, [this, guid = request.characterGuid](const bool isHeld)
			{
				REQUIRE_FALSE(held.contains(guid));
				held[guid] = isHeld;
			});
		}

		void Go(const PlacementRequest& request)
		{
			placed.erase(request.characterGuid);
			service->PlaceInGame(request, [this, guid = request.characterGuid](const std::optional<Placement>& placement)
			{
				placed[guid] = placement ? placement->shard : InstanceId();
			});
		}

		/// Puts a character into the Crypt.
		InstanceId Start(const uint64 guid)
		{
			const size_t orders = link.requested.size();
			Go(To(guid, Crypt));
			for (size_t i = orders; i < link.requested.size(); ++i)
			{
				service->OnShardOpened(link.requested[i].id);
			}
			service->OnEntered(guid);
			REQUIRE_FALSE(Place(guid).is_nil());
			return Place(guid);
		}

		uint32 Players(const InstanceId& shard) const { return service->GetDirectory().Find(shard)->players; }
	};
}

TEST_CASE_METHOD(HoldFixture, "A held place counts and is taken, whatever happened meanwhile", "[held_places]")
{
	const InstanceId home = Start(1);
	Hold(To(1, Alestia));
	REQUIRE(held.contains(1));
	CHECK(held[1]);
	CHECK(Place(1) == home);
	const InstanceId target = Held(1);
	REQUIRE((target == a || target == b));
	CHECK(Players(home) == 1);
	CHECK(Players(target) == 1);

	// The shard is full beyond its limits by now, and the other one is empty.
	Put({ 11, 12, 13 }, target);
	Go(To(1, Alestia));
	CHECK(placed[1] == target);
	CHECK(Place(1) == target);
	CHECK(Held(1).is_nil());
	CHECK(Players(home) == 0);
	CHECK(Players(target) == 4);

	// Used up: nothing ends later.
	Wait(2 * ShardService::HeldPlaceTime);
	CHECK(Place(1) == target);
}

TEST_CASE_METHOD(HoldFixture, "The answer waits for a shard that has to be created", "[held_places]")
{
	Put({ 11 }, a);
	Put({ 12 }, b);
	const InstanceId home = Start(1);
	service->OnShardClosed(a);
	link.requested.clear();

	Hold(To(1, Alestia));
	REQUIRE(link.requested.size() == 1);
	const InstanceId created = link.requested[0].id;
	CHECK_FALSE(held.contains(1));
	CHECK(Held(1) == created);

	SECTION("it opens, and the time counts from then on")
	{
		Wait(ShardService::HeldPlaceTime - Second);
		service->OnShardOpened(created);
		REQUIRE(held.contains(1));
		CHECK(held[1]);
		Wait(ShardService::HeldPlaceTime - Second);
		CHECK(Held(1) == created);
		Wait(Second);
		CHECK(Held(1).is_nil());
	}
	SECTION("it fails, and so does the next one")
	{
		service->OnShardFailed(created);
		REQUIRE(link.requested.size() == 2);
		CHECK_FALSE(held.contains(1));
		service->OnShardFailed(link.requested[1].id);
		REQUIRE(held.contains(1));
		CHECK_FALSE(held[1]);
		CHECK(Held(1).is_nil());
	}
	SECTION("the player gives up")
	{
		service->DropHeld(1);
		service->OnShardOpened(created);
		CHECK_FALSE(held.contains(1));
		CHECK(Held(1).is_nil());
	}
	SECTION("the player does not wait for the answer")
	{
		Go(To(1, Alestia));
		service->OnShardOpened(created);
		CHECK_FALSE(held.contains(1));
		CHECK(placed[1] == created);
		return;
	}
	CHECK(Place(1) == home);
}

TEST_CASE_METHOD(HoldFixture, "Without a node for the map nothing changes", "[held_places]")
{
	const InstanceId home = Start(1);
	Hold(To(1, 77));
	REQUIRE(held.contains(1));
	CHECK_FALSE(held[1]);
	CHECK(Place(1) == home);
	CHECK(Held(1).is_nil());
}

TEST_CASE_METHOD(HoldFixture, "A held place ends", "[held_places]")
{
	const InstanceId home = Start(1);
	Hold(To(1, Alestia));
	const InstanceId target = Held(1);
	REQUIRE_FALSE(target.is_nil());

	SECTION("after a minute")
	{
		Wait(ShardService::HeldPlaceTime - Second);
		CHECK(Held(1) == target);
		Wait(Second);
		CHECK(Place(1) == home);
	}
	SECTION("when the character stays")
	{
		service->DropHeld(1);
		CHECK(Place(1) == home);
	}
	SECTION("when the character logs out")
	{
		service->OnLeft(1, false);
	}
	SECTION("when its worker is lost")
	{
		service->OnWorkerLost({ 1 });
	}
	SECTION("with another one on another map")
	{
		Hold(To(1, Crypt));
		CHECK(held[1]);
		CHECK(Held(1) != target);
		service->DropHeld(1);
	}
	SECTION("when the character goes somewhere else")
	{
		Go(To(1, Crypt));
		CHECK(Place(1) == home);
	}
	CHECK(Held(1).is_nil());
	CHECK(Players(target) == 0);
}

TEST_CASE_METHOD(HoldFixture, "A place that ends serves the queue", "[held_places]")
{
	// Two places per shard, and a login needs one below the soft limit or a new shard.
	Start(1);
	Put({ 11, 12 }, a);
	Put({ 13 }, b);
	Hold(To(1, Alestia));
	REQUIRE(Held(1) == b);
	Login(20);
	REQUIRE(std::holds_alternative<Queued>(logins.at(20)));

	SECTION("dropped") { service->DropHeld(1); }
	SECTION("run out") { Wait(ShardService::HeldPlaceTime); }
	SECTION("logged out") { service->OnLeft(1, false); }
	SECTION("replaced by one on another map") { Hold(To(1, Crypt)); }
	SECTION("replaced by one a game master names") { REQUIRE(service->HoldIn(1, a)); }
	CHECK(ready == std::vector<uint64>{ 20 });
}

TEST_CASE_METHOD(HoldFixture, "When the shard of a held place is gone, the rules decide again", "[held_places]")
{
	Start(1);
	Hold(To(1, Alestia));
	const InstanceId target = Held(1);
	const InstanceId other = target == a ? b : a;

	service->OnShardClosed(target);
	CHECK(Held(1).is_nil());
	Go(To(1, Alestia));
	CHECK(placed[1] == other);
}

TEST_CASE_METHOD(HoldFixture, "Nobody is sent to the group while a place on another map is held", "[held_places]")
{
	// Two shards of the Crypt, the group is split.
	const InstanceId first = Start(1);
	const InstanceId second = Start(2);
	REQUIRE(first != second);
	Hold(To(2, Alestia));
	const InstanceId target = Held(2);
	REQUIRE_FALSE(target.is_nil());

	service->ReconcileGroup(5, 1, { 1, 2 });
	CHECK(link.moves.empty());
	CHECK(Held(2) == target);

	// It stays, so it follows after all.
	service->DropHeld(2);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	CHECK(link.moves[0].target == first);
}

TEST_CASE_METHOD(HoldFixture, "A move to the group ends when the character goes to another map", "[held_places]")
{
	const InstanceId first = Start(1);
	Start(2);
	service->ReconcileGroup(5, 1, { 1, 2 });
	REQUIRE(link.moves.size() == 1);
	const uint64 attempt = link.moves[0].number;

	SECTION("to another map")
	{
		Hold(To(2, Alestia));
		CHECK(held[2]);
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		CHECK_FALSE(service->IsMoving(2));
		const InstanceId target = Held(2);
		CHECK((target == a || target == b));

		// Late news of the move change nothing.
		service->OnMoveGivenUp(2, attempt);
		service->OnMoveFailed(2, attempt);
		CHECK(Held(2) == target);
		CHECK(link.moves.size() == 1);
	}
	SECTION("within the map its place is enough")
	{
		Hold(To(2, Crypt));
		CHECK(held[2]);
		CHECK(link.cancelled.empty());
		CHECK(service->IsMoving(2));
		CHECK(Held(2) == first);

		// It is not ours to give back.
		service->DropHeld(2);
		Wait(2 * ShardService::HeldPlaceTime);
		CHECK(Held(2) == first);
	}
}

TEST_CASE("An order of a game master takes the place of a held one", "[held_places]")
{
	HoldFixture f(10);
	f.Put({ 1 }, f.a);
	f.Hold(HoldFixture::To(1, Crypt));
	f.service->OnShardOpened(f.link.requested.back().id);
	REQUIRE(f.held[1]);
	REQUIRE(f.service->OrderMove(1, f.b));
	CHECK(f.Held(1) == f.b);

	// The time of the held place is no longer counted.
	f.Wait(2 * ShardService::HeldPlaceTime);
	CHECK(f.Held(1) == f.b);
	CHECK(f.service->IsMoving(1));
}

TEST_CASE("Whoever is about to leave a closing shard is left alone", "[held_places]")
{
	HoldFixture f(10);
	f.Put({ 1, 2 }, f.a);
	const auto hold = [&f]()
	{
		f.Hold(HoldFixture::To(1, Crypt));
		if (!f.link.requested.empty())
		{
			f.service->OnShardOpened(f.link.requested.back().id);
		}
		REQUIRE(f.held[1]);
	};

	bool isHeldFirst = GENERATE(true, false);
	if (isHeldFirst)
	{
		hold();
	}
	REQUIRE_FALSE(f.service->CloseShard(f.a, Second * 5));
	if (!isHeldFirst)
	{
		REQUIRE(f.Held(1) == f.b);
		hold();
	}
	const InstanceId target = f.Held(1);
	REQUIRE(target != f.b);
	CHECK(f.Held(2) == f.b);

	// It would be sent to a shard of another map.
	CHECK_FALSE(f.service->SwitchNow(1));
	f.Wait(Second * 10);
	REQUIRE(f.link.moves.size() == 1);
	CHECK(f.link.moves[0].guid == 2);
	CHECK(f.Held(1) == target);

	SECTION("it goes")
	{
		f.Go(HoldFixture::To(1, Crypt));
		CHECK(f.placed[1] == target);
	}
	SECTION("it stays and is sent out like everybody else")
	{
		f.Wait(ShardService::HeldPlaceTime);
		CHECK(f.Held(1) == f.b);
		CHECK(f.link.GetAttempt(1) != 0);
	}
}

TEST_CASE("The place held in a closing shard moves to the next one", "[held_places]")
{
	HoldFixture f(10);
	f.Start(1);
	f.Hold(HoldFixture::To(1, Alestia));
	const InstanceId target = f.Held(1);
	const InstanceId other = target == f.a ? f.b : f.a;

	REQUIRE_FALSE(f.service->CloseShard(target, Minute));
	CHECK(f.Held(1) == other);
	f.Go(HoldFixture::To(1, Alestia));
	CHECK(f.placed[1] == other);
}

TEST_CASE("A place held on the own map because the shard closes is enough", "[held_places]")
{
	HoldFixture f(10);
	f.Put({ 1 }, f.a);
	REQUIRE_FALSE(f.service->CloseShard(f.a, Minute * 5));
	REQUIRE(f.Held(1) == f.b);

	f.Hold(HoldFixture::To(1, Alestia));
	CHECK(f.held[1]);
	f.service->DropHeld(1);
	f.Wait(2 * ShardService::HeldPlaceTime);
	CHECK(f.Held(1) == f.b);
}

TEST_CASE_METHOD(HoldFixture, "A game master gets a place in the shard it names", "[held_places]")
{
	const InstanceId home = Start(1);
	Put({ 11, 12, 13 }, a);
	REQUIRE(service->HoldIn(1, a));
	CHECK(Held(1) == a);
	CHECK(Place(1) == home);
	Wait(ShardService::HeldPlaceTime);
	CHECK(Held(1).is_nil());
	CHECK_FALSE(service->HoldIn(1, InstanceId()));
}

TEST_CASE_METHOD(HoldFixture, "A shard that is still being created is no place a game master can name", "[held_places]")
{
	Put({ 11 }, a);
	Put({ 12 }, b);
	Start(1);
	service->OnShardClosed(a);
	link.requested.clear();
	Hold(To(1, Alestia));
	REQUIRE(link.requested.size() == 1);
	const InstanceId created = link.requested[0].id;
	CHECK_FALSE(service->HoldIn(1, created));

	// The place it names replaces the one that is waited for.
	REQUIRE(service->HoldIn(1, b));
	service->OnShardOpened(created);
	CHECK_FALSE(held.contains(1));
	CHECK(Held(1) == b);
}

TEST_CASE_METHOD(HoldFixture, "Asking again for the same map holds the place for longer", "[held_places]")
{
	Start(1);
	Hold(To(1, Alestia));
	Wait(ShardService::HeldPlaceTime - Second);
	Hold(To(1, Alestia));
	CHECK(held[1]);
	Wait(ShardService::HeldPlaceTime - Second);
	CHECK_FALSE(Held(1).is_nil());
	Wait(Second);
	CHECK(Held(1).is_nil());
}

TEST_CASE("The end of a closing does not take a place on another map away", "[held_places]")
{
	HoldFixture f(10);
	f.Put({ 1 }, f.a);
	REQUIRE_FALSE(f.service->CloseShard(f.a, Minute * 5));
	REQUIRE(f.Held(1) == f.b);
	f.Hold(HoldFixture::To(1, Crypt));
	f.service->OnShardOpened(f.link.requested.back().id);
	REQUIRE(f.held[1]);
	const InstanceId target = f.Held(1);
	REQUIRE(target != f.b);

	// Its node gives up the shard before the character has left.
	f.service->OnShardClosed(f.a);
	CHECK(f.Held(1) == target);
}

TEST_CASE_METHOD(HoldFixture, "Whose held place is gone follows the group again", "[held_places]")
{
	const InstanceId first = Start(1);
	Start(2);
	Hold(To(2, Alestia));
	service->OnShardClosed(Held(2));
	REQUIRE(Held(2).is_nil());

	service->ReconcileGroup(5, 1, { 1, 2 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	CHECK(link.moves[0].target == first);
}
