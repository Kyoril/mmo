// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "recording_shard_link.h"

#include <algorithm>

using namespace mmo;

namespace
{
	constexpr MapId Alestia = 0;
	constexpr MapId Crypt = 1;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;
	constexpr GameTime Second = constants::OneSecond;
	constexpr GameTime Minute = constants::OneMinute;

	using Kind = ClosingNotice::Kind;

	/// Two shards of one map: the first one on node A, the second one on node B.
	struct ClosingFixture
	{
		GameTime now = 1000 * Minute;
		RecordingShardLink link;
		std::unique_ptr<ShardService> service;
		std::vector<std::pair<uint64, ClosingNotice>> notices;
		std::vector<uint64> ready;
		std::map<uint64, LoginResult> logins;
		InstanceId a;
		InstanceId b;
		InstanceId c;

		explicit ClosingFixture(const uint32 softLimit = 10, const uint32 maxShards = 2, const bool autoMerge = false)
		{
			ShardLimits limits;
			limits.maxShardsPerMap = maxShards;
			limits.softLimit = softLimit;
			limits.hardLimit = softLimit * 2;
			limits.autoMerge = autoMerge;
			service = std::make_unique<ShardService>(limits, link, [](uint64, uint64) { return SocialRelation::None; }, [this]() { return now; });
			service->closingNotice.connect([this](const uint64 guid, const ClosingNotice& notice) { notices.emplace_back(guid, notice); });
			service->queuePlaceReady.connect([this](const uint64 guid) { ready.push_back(guid); });
			service->OnNodeChanged(NodeA, { Alestia, Crypt }, 1000);
			service->OnNodeChanged(NodeB, { Alestia, Crypt }, 1000);
		}

		/// Opens shards by filling them up one after the other. Nobody is left inside.
		void OpenShards(const uint32 count)
		{
			uint64 guid = 1000;
			while (link.requested.size() < count)
			{
				REQUIRE(guid < 1500);
				Login(++guid);
				service->OnShardOpened(link.requested.back().id);
			}
			a = link.requested[0].id;
			b = link.requested[1].id;
			c = count > 2 ? link.requested[2].id : InstanceId{};
			REQUIRE(link.requested[0].node != link.requested[1].node);
			for (; guid > 1000; --guid)
			{
				service->OnLeft(guid, false);
			}
		}

		void OpenTwoShards() { OpenShards(2); }

		static PlacementRequest Request(const uint64 guid)
		{
			PlacementRequest request;
			request.characterGuid = guid;
			request.mapId = Alestia;
			return request;
		}

		void Login(const uint64 guid, const uint64 leader = 0, std::vector<uint64> members = {})
		{
			PlacementRequest request = Request(guid);
			request.groupLeader = leader;
			request.groupMembers = std::move(members);
			logins.erase(guid);
			service->PlaceAtLogin(request, [this, guid](const LoginResult& result) { logins.insert_or_assign(guid, result); });
		}

		InstanceId LoginShard(const uint64 guid) const
		{
			const auto* placement = std::get_if<Placement>(&logins.at(guid));
			return placement ? placement->shard : InstanceId{};
		}

		void Put(const std::vector<uint64>& guids, const InstanceId& shard)
		{
			for (const uint64 guid : guids)
			{
				REQUIRE(service->PlaceInto(guid, shard, LocaleIndex::enUS));
				service->OnEntered(guid);
			}
		}

		InstanceId Place(const uint64 guid) const { return service->GetDirectory().GetShardOf(guid); }
		InstanceId Held(const uint64 guid) const { return service->GetDirectory().GetReservation(guid); }

		/// Lets the time pass in steps of a second.
		void Wait(const GameTime time)
		{
			for (const GameTime end = now + time; now < end;)
			{
				now += Second;
				service->Update();
			}
		}

		/// The node carries the move of a character out.
		void Arrive(const uint64 guid)
		{
			const InstanceId target = Held(guid);
			REQUIRE(service->PlaceInto(guid, target, LocaleIndex::enUS));
			service->OnEntered(guid);
		}

		uint32 Count(const uint64 guid, const Kind kind) const
		{
			return static_cast<uint32>(std::count_if(notices.begin(), notices.end(), [=](const auto& entry) { return entry.first == guid && entry.second.kind == kind; }));
		}
	};
}

TEST_CASE("closing a shard holds a place for everybody and tells them", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3 }, f.b);

	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	CHECK(f.Held(1) == f.b);
	CHECK(f.Held(2) == f.b);
	CHECK(f.service->GetDirectory().Find(f.b)->players == 3);
	CHECK(f.Count(1, Kind::Countdown) == 1);
	CHECK(f.Count(3, Kind::Countdown) == 0);
	CHECK(f.service->GetClosingTime(1) == std::optional<GameTime>(10 * Minute));
	CHECK_FALSE(f.service->GetClosingTime(3));

	const auto again = f.service->CloseShard(f.a, 10 * Minute);
	REQUIRE(again);
	CHECK(again->reason == ClosingRefusal::Reason::AlreadyClosing);
}

TEST_CASE("a shard whose players do not fit elsewhere does not close", "[shard_closing_service]")
{
	ClosingFixture f(3);
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3, 4 }, f.b);

	const auto refusal = f.service->CloseShard(f.a, Minute);
	REQUIRE(refusal);
	CHECK(refusal->reason == ClosingRefusal::Reason::NoRoom);
	CHECK(refusal->missingPlaces == 1);
	CHECK(f.Held(1).is_nil());
	CHECK(f.notices.empty());
	CHECK(f.service->GetDirectory().Locate(f.a)->state == ShardState::Open);
	CHECK(f.service->CloseShard(GenerateInstanceId(), Minute)->reason == ClosingRefusal::Reason::UnknownShard);
}

TEST_CASE("the last shard of a map does not close", "[shard_closing_service]")
{
	ClosingFixture f;
	f.Login(1);
	const auto refusal = f.service->CloseShard(f.link.requested[0].id, Minute);
	REQUIRE(refusal);
	CHECK(refusal->reason == ClosingRefusal::Reason::NotOpen);

	f.service->OnShardOpened(f.link.requested[0].id);
	CHECK(f.service->CloseShard(f.link.requested[0].id, Minute)->reason == ClosingRefusal::Reason::LastShard);
}

TEST_CASE("half-empty shards are merged after ten minutes without a break", "[shard_closing_service]")
{
	ClosingFixture f(10, 2, true);
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3, 4, 5 }, f.b);

	f.Wait(9 * Minute);
	CHECK(f.notices.empty());

	SECTION("the smaller one closes")
	{
		f.Wait(Minute + 2 * Second);
		CHECK(f.Count(1, Kind::Countdown) == 1);
		CHECK(f.Count(3, Kind::Countdown) == 0);
		CHECK(f.Held(1) == f.b);
	}
	SECTION("a break starts the time again")
	{
		f.Put({ 6, 7, 8, 9 }, f.b);
		f.Wait(2 * Second);
		f.service->OnLeft(9, false);
		f.Wait(9 * Minute);
		CHECK(f.notices.empty());
		f.Wait(Minute + 2 * Second);
		CHECK(f.Count(1, Kind::Countdown) == 1);
	}
	SECTION("not while the realm is about to stop")
	{
		f.service->SetMergingPaused(true);
		f.Wait(20 * Minute);
		CHECK(f.notices.empty());
	}
}

TEST_CASE("an automatic merge leaves a fifth of the soft limit free", "[shard_closing_service]")
{
	ClosingFixture f(10, 2, true);
	f.OpenTwoShards();
	f.Put({ 1, 2, 3, 4 }, f.a);
	f.Put({ 11, 12, 13, 14, 15 }, f.b);
	f.Wait(15 * Minute);
	CHECK(f.notices.empty());

	// By hand up to the soft limit.
	CHECK_FALSE(f.service->CloseShard(f.a, Minute));
}

TEST_CASE("held places keep others out", "[shard_closing_service]")
{
	ClosingFixture f(3);
	f.OpenTwoShards();
	f.Put({ 1 }, f.a);
	f.Put({ 3, 4 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	// The closing shard does not count, so a third one may open.
	f.Login(9);
	REQUIRE(f.link.requested.size() == 3);
	f.service->OnShardOpened(f.link.requested[2].id);
	CHECK(f.LoginShard(9) == f.link.requested[2].id);
}

TEST_CASE("the held place survives a logout until the shard is gone", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	f.service->OnLeft(1, false);
	CHECK(f.Held(1) == f.b);

	SECTION("a login uses it")
	{
		f.Login(1);
		CHECK(f.LoginShard(1) == f.b);
		CHECK(f.Held(1).is_nil());
	}
	SECTION("it ends with the shard")
	{
		f.service->OnShardClosed(f.a);
		CHECK(f.Held(1).is_nil());
	}
}

TEST_CASE("group members inside stay together and nobody is pulled out or in", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3, 4 }, f.b);
	f.service->ReconcileGroup(7, 1, { 1, 2 });
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	// The leader goes first.
	REQUIRE(f.service->SwitchNow(1));
	f.Arrive(1);
	f.Wait(5 * Second);
	CHECK(f.link.moves.size() == 1);
	CHECK(f.Place(2) == f.a);

	SECTION("somebody outside who joins the group goes to its target")
	{
		f.service->OnLeftGroup(1);
		f.service->ReconcileGroup(7, 2, { 2, 3 });
		f.Wait(5 * Second);
		// 3 is in the target already.
		CHECK(f.link.moves.size() == 1);
	}
}

TEST_CASE("whoever joins a group in a closing shard meets it at its target", "[shard_closing_service]")
{
	ClosingFixture f(4, 3);
	f.OpenShards(3);
	const InstanceId c = f.c;
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3, 4, 5, 6 }, f.b);
	f.Put({ 9 }, c);
	f.service->ReconcileGroup(7, 1, { 1, 2 });
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.Held(1) == c);

	f.service->ReconcileGroup(7, 1, { 1, 2, 3 });
	REQUIRE(f.link.moves.size() == 1);
	CHECK(f.link.moves[0].guid == 3);
	CHECK(f.link.moves[0].target == c);

	// With a loading screen the character asks for a place: not in the closing shard.
	PlacementRequest request = ClosingFixture::Request(3);
	request.groupLeader = 1;
	request.groupMembers = { 1, 2, 3 };
	std::optional<Placement> placement;
	f.service->PlaceInGame(request, [&placement](const auto& result) { placement = result; });
	REQUIRE(placement);
	CHECK(placement->shard == c);
	CHECK_FALSE(placement->groupShardFull);
}

TEST_CASE("a group member may enter a closing shard unless it is about to end", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	SECTION("early")
	{
		f.Login(2, 1, { 1, 2 });
		CHECK(f.LoginShard(2) == f.a);
		f.service->OnEntered(2);
		f.Wait(Second);
		CHECK(f.Held(2) == f.b);
		CHECK(f.service->GetClosingTime(2));
	}
	SECTION("late")
	{
		f.Wait(8 * Minute + Second);
		f.Login(2, 1, { 1, 2 });
		CHECK(f.LoginShard(2) == f.b);
	}
}

TEST_CASE("the held place follows the leader of the group", "[shard_closing_service]")
{
	ClosingFixture f(4, 3);
	f.OpenShards(3);
	const InstanceId c = f.c;
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3 }, f.b);
	f.Put({ 9 }, c);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	const InstanceId other = f.Held(1) == f.b ? c : f.b;
	const uint64 leader = other == c ? 9 : 3;
	f.service->ReconcileGroup(7, leader, { 1, leader });
	CHECK(f.Held(1) == other);
	CHECK(f.Place(1) == f.a);
}

TEST_CASE("switching moves one player and asks the group once", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2, 4 }, f.a);
	f.Put({ 3 }, f.b);
	f.service->ReconcileGroup(7, 1, { 1, 2, 4 });
	CHECK_FALSE(f.service->SwitchNow(1));
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	REQUIRE(f.service->SwitchNow(2));
	REQUIRE(f.link.moves.size() == 1);
	CHECK(f.link.moves[0].guid == 2);
	CHECK(f.link.moves[0].target == f.b);
	CHECK(f.link.moves[0].urgency == MoveUrgency::WhenFree);
	CHECK(f.Count(1, Kind::GroupSwitches) == 1);
	CHECK(f.Count(2, Kind::GroupSwitches) == 0);
	CHECK(f.Count(4, Kind::GroupSwitches) == 1);
	CHECK_FALSE(f.service->SwitchNow(2));

	f.Arrive(2);
	CHECK(f.Place(2) == f.b);
	CHECK_FALSE(f.service->GetClosingTime(2));

	REQUIRE(f.service->SwitchNow(1));
	CHECK(f.Count(4, Kind::GroupSwitches) == 1);
}

TEST_CASE("a failed switch keeps the place and can be repeated", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.service->SwitchNow(1));

	f.service->OnMoveGivenUp(1);
	CHECK(f.link.moves.size() == 2);
	CHECK(f.Count(1, Kind::SwitchFailed) == 0);

	f.service->OnMoveFailed(1);
	CHECK(f.Count(1, Kind::SwitchFailed) == 1);
	CHECK(f.Held(1) == f.b);
	CHECK(f.service->SwitchNow(1));
}

TEST_CASE("a switch with a loading screen ends at the held place", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3 }, f.b);
	f.service->ReconcileGroup(7, 2, { 1, 2 });
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.service->SwitchNow(1));

	PlacementRequest request = ClosingFixture::Request(1);
	request.groupLeader = 2;
	request.groupMembers = { 1, 2 };
	std::optional<Placement> placement;
	f.service->PlaceInGame(request, [&placement](const auto& result) { placement = result; });
	REQUIRE(placement);
	CHECK(placement->shard == f.b);
	CHECK_FALSE(placement->groupShardFull);
}

TEST_CASE("at zero everybody is sent out, a few per second", "[shard_closing_service]")
{
	ClosingFixture f(40);
	f.OpenTwoShards();
	std::vector<uint64> players;
	for (uint64 guid = 1; guid <= 15; ++guid)
	{
		players.push_back(guid);
	}
	f.Put(players, f.a);
	f.Put({ 100 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, Minute));
	REQUIRE(f.service->SwitchNow(15));

	f.Wait(Minute - Second);
	CHECK(f.link.moves.size() == 1);
	CHECK(f.link.ended.empty());

	f.Wait(Second);
	CHECK(f.link.ended == std::vector<InstanceId>{ f.a });
	CHECK(f.link.moves.size() == 11);
	f.Wait(Second);
	REQUIRE(f.link.moves.size() == 16);
	CHECK(std::all_of(f.link.moves.begin() + 1, f.link.moves.end(), [](const auto& move) { return move.urgency == MoveUrgency::Forced; }));

	SECTION("the second failure leads to a loading screen")
	{
		f.service->OnMoveFailed(1);
		f.Wait(Second);
		CHECK(f.link.moves.back().guid == 1);
		CHECK(f.link.moves.back().urgency == MoveUrgency::Forced);
		f.service->OnMoveFailed(1);
		f.Wait(Second);
		CHECK(f.link.moves.back().urgency == MoveUrgency::ForcedLoadingScreen);
		CHECK(f.Count(1, Kind::SwitchFailed) == 0);
	}
	SECTION("the rest is logged out after two minutes")
	{
		f.Wait(2 * Minute - 2 * Second);
		CHECK(f.link.forceClosed.empty());
		f.Wait(3 * Second);
		CHECK(f.link.forceClosed.size() >= 2);
	}
	SECTION("an empty shard closes")
	{
		for (const uint64 guid : players)
		{
			f.Arrive(guid);
		}
		f.Wait(Second);
		CHECK(f.link.closed.back() == f.a);
	}
}

TEST_CASE("a lost target is replaced, even beyond the limits", "[shard_closing_service]")
{
	ClosingFixture f(4, 3);
	f.OpenShards(3);
	const InstanceId c = f.c;
	f.Put({ 1 }, f.a);
	f.Put({ 3, 4, 5, 6 }, f.b);
	f.Put({ 9 }, c);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.Held(1) == c);
	REQUIRE(f.service->SwitchNow(1));

	f.service->OnShardClosed(c);
	f.Wait(Second);
	CHECK_FALSE(f.Held(1).is_nil());
	CHECK(f.Held(1) != c);
	CHECK(f.Count(1, Kind::SwitchFailed) == 1);
	CHECK(f.service->GetClosingTime(1));
}

TEST_CASE("without any other place the shard opens again", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));

	// Node B goes and node A is all that is left: a new shard would open there.
	f.service->OnNodeChanged(f.link.requested[0].node, {}, 1000);
	f.service->OnNodeLost(f.link.requested[1].node);
	f.Wait(Second);
	CHECK(f.Count(1, Kind::Reopened) == 1);
	CHECK(f.service->GetDirectory().Locate(f.a)->state == ShardState::Open);
	CHECK(f.Held(1).is_nil());
	CHECK_FALSE(f.service->GetClosingTime(1));
}

TEST_CASE("leaving a closing shard is no shard change that counts", "[shard_closing_service]")
{
	ClosingFixture f(10, 3);
	f.OpenShards(3);
	f.Put({ 3 }, f.b);

	// Two changes that count.
	f.Put({ 1 }, f.a);
	f.Put({ 1 }, f.b);
	f.Put({ 1 }, f.a);
	const ShardDirectory& directory = f.service->GetDirectory();

	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.service->SwitchNow(1));
	f.Arrive(1);
	const InstanceId target = f.Place(1);
	CHECK(directory.GetLastShard(1, Alestia) == target);
	CHECK_FALSE(directory.IsGroupRulePaused(1, Alestia, f.now));

	// The next one is the third.
	f.Put({ 1 }, target == f.b ? f.c : f.b);
	CHECK(directory.IsGroupRulePaused(1, Alestia, f.now));
}

TEST_CASE("the held place survives a logout on the way", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1, 2 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.service->SwitchNow(1));

	f.service->OnLeft(1, false);
	CHECK(f.Held(1) == f.b);
	f.Login(1);
	CHECK(f.LoginShard(1) == f.b);
}

TEST_CASE("a place is found again after a dungeon", "[shard_closing_service]")
{
	ClosingFixture f;
	f.OpenTwoShards();
	f.Put({ 1 }, f.a);
	f.Put({ 3 }, f.b);
	REQUIRE_FALSE(f.service->CloseShard(f.a, 10 * Minute));
	REQUIRE(f.service->PlaceInDungeon(1, Crypt, std::nullopt));
	CHECK(f.Held(1).is_nil());

	std::optional<Placement> placement;
	f.service->PlaceInGame(ClosingFixture::Request(1), [&placement](const auto& result) { placement = result; });
	REQUIRE(placement);
	CHECK(placement->shard == f.b);
}
