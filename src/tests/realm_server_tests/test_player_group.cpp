// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "mock_databases.h"
#include "message_bus_fixture.h"
#include "recording_shard_link.h"

#include "realm_server/player_group.h"
#include "realm_server/player_manager.h"
#include "realm_server/motd_manager.h"
#include "base/timer_queue.h"

#include "asio/io_service.hpp"

using namespace mmo;

namespace
{
    /// Runs database work inline against `database`, and results inline too.
    ///
    /// The pool is not involved here: these tests assert on manager behaviour, not on routing,
    /// so the ordering key is ignored and the work is handed the mock directly.
    template <class TInterface>
    typename mmo::AsyncDatabaseT<TInterface>::WorkDispatcher inlineWorker(TInterface& database)
    {
        return [&database](mmo::uint64, std::function<void(TInterface&)> work) { work(database); };
    }

    void syncResult(std::function<void()> action) { action(); }

    struct PlayerGroupFixture
    {
        asio::io_service io;
        TimerQueue timerQueue{ io };

        MockMOTDDatabase motdDb;
        AsyncMOTDDatabase asyncMotdDb{ inlineWorker<IMOTDDatabase>(motdDb), syncResult };
        MOTDManager motdMgr{ asyncMotdDb };
        MessageBusFixture messages;
        PlayerManager playerMgr{ 100, motdMgr, messages.bus };

        MockGroupDatabase groupDb;

        RecordingShardLink link;
        ShardService shards{ TwoShards(), link, [](uint64, uint64) { return SocialRelation::None; }, []() { return GameTime(constants::OneHour); } };

        /// The second character on a map opens the second shard.
        static ShardLimits TwoShards()
        {
            ShardLimits limits;
            limits.maxShardsPerMap = 2;
            limits.softLimit = 1;
            limits.hardLimit = 10;
            return limits;
        }

        std::shared_ptr<PlayerGroup> MakeGroup(uint64 id = 1)
        {
            return std::make_shared<PlayerGroup>(
                id, playerMgr,
                AsyncGroupDatabase{ inlineWorker<IGroupDatabase>(groupDb), syncResult },
                timerQueue, shards);
        }
    };
}

TEST_CASE("PlayerGroup GetId returns the id passed to the constructor", "[player_group]")
{
    PlayerGroupFixture f;
    auto group = f.MakeGroup(42);
    REQUIRE(group->GetId() == 42);
}

TEST_CASE("PlayerGroup GetLeader returns 0 before Create is called", "[player_group]")
{
    PlayerGroupFixture f;
    auto group = f.MakeGroup(1);
    REQUIRE(group->GetLeader() == 0);
}

TEST_CASE("PlayerGroup IsFull returns false for empty group", "[player_group]")
{
    PlayerGroupFixture f;
    auto group = f.MakeGroup(1);
    REQUIRE_FALSE(group->IsFull());
}

TEST_CASE("PlayerGroup IsMember returns false for unknown guid", "[player_group]")
{
    PlayerGroupFixture f;
    auto group = f.MakeGroup(1);
    group->Create(100, "TestLeader"); // leader must be set before IsMember is valid
    // Leader is a member; an unknown guid is not
    REQUIRE(group->IsMember(100));
    REQUIRE_FALSE(group->IsMember(9999));
}

TEST_CASE("PlayerGroup AddInvite returns PartyResult::Ok for valid invite", "[player_group]")
{
    PlayerGroupFixture f;
    auto group = f.MakeGroup(1);
    group->Create(100, "TestLeader");

    const PartyResult result = group->AddInvite(200);
    // Should accept the invite (not a member, group not full)
    REQUIRE(result == PartyResult::Ok);
}

namespace
{
    /// A group of three on one map: 100 leads and is in First, 200 and 300 are in Second.
    struct SplitGroupFixture : PlayerGroupFixture
    {
        InstanceId first;
        InstanceId second;
        std::shared_ptr<PlayerGroup> group;

        SplitGroupFixture()
        {
            shards.OnNodeChanged(1, { 0 }, 100);
            first = Enter(100);
            second = Enter(200);
            REQUIRE(first != second);
            REQUIRE(shards.PlaceInto(300, second, LocaleIndex::enUS));
            shards.OnEntered(300);

            group = MakeGroup();
            group->Create(100, "Leader");
            Join(200);
        }

        InstanceId Enter(const uint64 guid)
        {
            PlacementRequest request;
            request.characterGuid = guid;
            InstanceId shard;
            shards.PlaceInGame(request, [&shard](const std::optional<Placement>& placement) { shard = placement->shard; });
            shards.OnShardOpened(link.requested.back().id);
            shards.OnEntered(guid);
            return shard;
        }

        void Join(const uint64 guid)
        {
            REQUIRE(group->AddInvite(guid) == party_result::Ok);
            REQUIRE(group->AddMember(guid, "Member") == party_result::Ok);
        }
    };
}

TEST_CASE_METHOD(SplitGroupFixture, "PlayerGroup sends a new member to the leader's shard", "[player_group][group]")
{
    REQUIRE(link.moves.size() == 1);
    CHECK(link.moves[0].guid == 200);
    CHECK(link.moves[0].target == first);
}

TEST_CASE_METHOD(SplitGroupFixture, "PlayerGroup gathers around a new leader", "[player_group][group]")
{
    group->SetLeader(200);
    CHECK(link.cancelled == std::vector<uint64>{ 200 });
    REQUIRE(link.moves.size() == 2);
    CHECK(link.moves[1].guid == 100);
    CHECK(link.moves[1].target == second);
}

TEST_CASE_METHOD(SplitGroupFixture, "PlayerGroup lets a removed member stay where it is", "[player_group][group]")
{
    Join(300);
    group->RemoveMember(200);
    CHECK(link.cancelled == std::vector<uint64>{ 200 });

    shards.Update();
    CHECK(link.moves.size() == 2);
}

TEST_CASE_METHOD(SplitGroupFixture, "PlayerGroup no longer gathers anybody after it was disbanded", "[player_group][group]")
{
    group->Disband(false);
    CHECK(link.cancelled == std::vector<uint64>{ 200 });

    shards.Update();
    CHECK(link.moves.size() == 1);
}

TEST_CASE("A member in another instance of the viewer's map is reported as such", "[player_group]")
{
    const InstanceId first = InstanceId::from_string("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c").value();
    const InstanceId second = InstanceId::from_string("11111111-9c4b-42d1-b1df-8bbf37e7e50c").value();
    constexpr uint16 Online = group_member_status::Online;

    CHECK(GetReportedMemberStatus(1, second, 1, first) == (Online | group_member_status::OtherShard));
    CHECK(GetReportedMemberStatus(1, first, 1, first) == Online);
    CHECK(GetReportedMemberStatus(2, second, 1, first) == Online);

    // Neither is in a world yet: nothing is known about their instance.
    CHECK(GetReportedMemberStatus(1, InstanceId{}, 1, first) == Online);
    CHECK(GetReportedMemberStatus(1, second, 1, InstanceId{}) == Online);
}
