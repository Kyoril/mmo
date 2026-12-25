// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/sessions/group_sessions.h"

using namespace mmo;

namespace
{
	constexpr WorkerId OtherWorker = 2;
	constexpr uint64 Party = 7;

	// Anna and Bert are played here, in sessions 11 and 12. Carl is on the other worker, Dora is offline.
	constexpr uint64 Anna = 1;
	constexpr uint64 Bert = 2;
	constexpr uint64 Carl = 3;
	constexpr uint64 Dora = 4;

	using Ids = std::vector<uint64>;

	GroupRoster MakeRoster(const Ids& members = { Anna, Bert, Carl, Dora }, const uint64 leader = Anna)
	{
		GroupRoster roster{ Party, leader, loot_method::GroupLoot, 0, 2 };
		for (const uint64 member : members)
		{
			roster.members.push_back({ member, "Name", static_cast<uint8>(member != Dora), member == Carl ? OtherWorker : LocalWorker });
		}
		return roster;
	}

	struct SessionsFixture
	{
		GroupSessions sessions;

		SessionsFixture()
		{
			sessions.Begin(11, Anna);
			sessions.Begin(12, Bert);
		}
	};
}

TEST_CASE_METHOD(SessionsFixture, "A roster counts for all members of the worker", "[group_sessions]")
{
	CHECK_FALSE(sessions.GetRoster(Anna));
	const RosterChange change = sessions.SetRoster(MakeRoster());
	CHECK(change.members == Ids{ Anna, Bert });
	CHECK(change.joined == Ids{ Anna, Bert });
	CHECK(change.removed.empty());
	CHECK_FALSE(change.isNewLeader);
	CHECK_FALSE(change.isNewLoot);
	REQUIRE(sessions.GetRoster(Bert));
	CHECK(sessions.GetRoster(Bert)->leader == Anna);

	const RosterChange again = sessions.SetRoster(MakeRoster());
	CHECK(again.members == Ids{ Anna, Bert });
	CHECK(again.joined.empty());

	sessions.Begin(13, Dora);
	CHECK(sessions.GetRoster(Dora));
	CHECK(sessions.SetRoster(MakeRoster()).members == Ids{ Anna, Bert, Dora });
}

TEST_CASE_METHOD(SessionsFixture, "A member who is missing in the next roster was removed", "[group_sessions]")
{
	sessions.SetRoster(MakeRoster());
	CHECK(sessions.SetRoster(MakeRoster({ Anna, Carl })).removed == Ids{ Bert });
	CHECK_FALSE(sessions.GetRoster(Bert));
	CHECK(sessions.GetRoster(Anna));
	CHECK(sessions.SetRoster(MakeRoster({ Anna, Carl })).removed.empty());

	// The last one here.
	CHECK(sessions.SetRoster(MakeRoster({ Carl, Dora }, Carl)).removed == Ids{ Anna });
	CHECK_FALSE(sessions.GetRoster(Anna));
	CHECK_FALSE(sessions.GetRoster(Carl));
}

TEST_CASE_METHOD(SessionsFixture, "Changes of leader and loot rules are noticed once", "[group_sessions]")
{
	sessions.SetRoster(MakeRoster());
	GroupRoster roster = MakeRoster();
	roster.leader = Bert;
	RosterChange change = sessions.SetRoster(roster);
	CHECK(change.isNewLeader);
	CHECK_FALSE(change.isNewLoot);

	const auto isNewLoot = [this, &roster]()
	{
		const RosterChange loot = sessions.SetRoster(roster);
		CHECK_FALSE(loot.isNewLeader);
		return loot.isNewLoot;
	};
	CHECK_FALSE(isNewLoot());
	roster.lootMethod = loot_method::MasterLoot;
	CHECK(isNewLoot());
	roster.lootMaster = Bert;
	CHECK(isNewLoot());
	roster.lootThreshold = 4;
	CHECK(isNewLoot());
	CHECK_FALSE(isNewLoot());
}

TEST_CASE("Workers that hear of new loot rules at different times both tell them last", "[group_sessions]")
{
	const GroupRoster before = MakeRoster();
	GroupRoster after = before;
	after.lootMethod = loot_method::MasterLoot;
	after.lootMaster = Bert;

	GroupSessions here;
	here.Begin(1, Anna);
	GroupSessions there;
	there.Begin(1, Carl);
	(void)here.SetRoster(before);
	(void)there.SetRoster(before);

	const RosterChange first = there.SetRoster(after);
	CHECK(first.isNewLoot);
	CHECK(first.members == Ids{ Carl });

	// Somebody at the slower one logs in and brings the old rules along.
	here.Begin(2, Bert);
	CHECK(here.GetRoster(Bert)->lootMethod == loot_method::GroupLoot);
	const RosterChange second = here.SetRoster(after);
	CHECK(second.isNewLoot);
	CHECK(second.members == Ids{ Anna, Bert });
}

TEST_CASE_METHOD(SessionsFixture, "Who is online is found by worker", "[group_sessions]")
{
	CHECK(sessions.GetOnline(Anna).empty());
	sessions.SetRoster(MakeRoster());
	CHECK(sessions.GetOnline(Anna) == std::map<WorkerId, Ids>{ { LocalWorker, { Anna, Bert } }, { OtherWorker, { Carl } } });
	CHECK(sessions.GetOnline(Anna, { Anna, Carl }) == std::map<WorkerId, Ids>{ { LocalWorker, { Bert } } });
}

TEST_CASE_METHOD(SessionsFixture, "A roster is forgotten with the last session of a member", "[group_sessions]")
{
	sessions.Begin(21, Anna);
	sessions.SetRoster(MakeRoster({ Anna, Carl }));
	sessions.Remove(11);
	CHECK(sessions.GetRoster(Anna));
	sessions.Remove(12);
	sessions.Remove(99);
	CHECK(sessions.GetRoster(Anna));

	SECTION("the session ends")
	{
		sessions.Remove(21);
		CHECK_FALSE(sessions.GetRoster(Anna));
	}
	SECTION("the session plays somebody else")
	{
		sessions.Begin(21, Dora);
		CHECK_FALSE(sessions.GetRoster(Anna));
	}
	sessions.SetRoster(MakeRoster({ Anna, Carl }));
	CHECK_FALSE(sessions.GetRoster(Carl));
}

TEST_CASE_METHOD(SessionsFixture, "A group that ends is told to its members here", "[group_sessions]")
{
	sessions.SetRoster(MakeRoster());
	CHECK(sessions.Disband(99).empty());
	CHECK(sessions.Disband(Party) == Ids{ Anna, Bert });
	CHECK_FALSE(sessions.GetRoster(Anna));
	CHECK(sessions.Disband(Party).empty());
}

TEST_CASE_METHOD(SessionsFixture, "The end of an old group does not touch the new one", "[group_sessions]")
{
	sessions.SetRoster(MakeRoster({ Anna, Bert }));
	GroupRoster next = MakeRoster({ Anna, Carl });
	next.group = 8;
	CHECK(sessions.SetRoster(next).joined == Ids{ Anna });
	sessions.Disband(Party);
	REQUIRE(sessions.GetRoster(Anna));
	CHECK(sessions.GetRoster(Anna)->group == 8);
}

TEST_CASE("Messages between the workers of a group arrive as they were sent", "[group_sessions]")
{
	MessageBusFixture messages;
	const Endpoint self = Endpoint::Worker(LocalWorker);
	const InstanceId instance = InstanceId::from_string("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c").value();

	GroupMemberStats stats;
	GroupText text;
	GroupPing ping;
	messages.bus.Handle<GroupMemberStats>(self, [&stats](Endpoint, const GroupMemberStats& message) { stats = message; });
	messages.bus.Handle<GroupText>(self, [&text](Endpoint, const GroupText& message) { text = message; });
	messages.bus.Handle<GroupPing>(self, [&ping](Endpoint, const GroupPing& message) { ping = message; });
	messages.bus.Send(self, self, GroupMemberStats{ Anna, 10, 20, 3, 40, 50, 6, 70, instance, 8.5f, 9.5f, 10.5f, { Bert } });
	messages.bus.Send(self, self, GroupText{ Anna, 5, "Hello", { Anna, Bert } });
	messages.bus.Send(self, self, GroupPing{ Anna, 1, 77, 1.5f, 2.5f, 3.5f, { Bert } });
	messages.Deliver();

	CHECK(stats.character == Anna);
	CHECK(std::vector<uint32>{ stats.health, stats.maxHealth, stats.powerType, stats.power, stats.maxPower, stats.level, stats.map } == std::vector<uint32>{ 10, 20, 3, 40, 50, 6, 70 });
	CHECK(stats.instance == instance);
	CHECK(std::vector<float>{ stats.x, stats.y, stats.z } == std::vector<float>{ 8.5f, 9.5f, 10.5f });
	CHECK(stats.recipients == Ids{ Bert });
	CHECK(text.sender == Anna);
	CHECK(text.type == 5);
	CHECK(text.text == "Hello");
	CHECK(text.recipients == Ids{ Anna, Bert });
	CHECK(ping.sender == Anna);
	CHECK(ping.isUnit == 1);
	CHECK(ping.unit == 77);
	CHECK(std::vector<float>{ ping.x, ping.y, ping.z } == std::vector<float>{ 1.5f, 2.5f, 3.5f });
	CHECK(ping.recipients == Ids{ Bert });
}

TEST_CASE("A member in another instance of the viewer's map is reported as such", "[group_sessions]")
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
