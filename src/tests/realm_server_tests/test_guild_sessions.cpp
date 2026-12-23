// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/sessions/guild_sessions.h"

using namespace mmo;

namespace
{
	using Members = std::set<uint64>;
	using Workers = std::vector<WorkerId>;

	constexpr uint64 Owls = 7;
	constexpr uint64 Bears = 8;
}

TEST_CASE("Sessions know the guild of their character once they were told", "[guild]")
{
	GuildSessions sessions;
	CHECK_FALSE(sessions.GetGuild(1));
	sessions.Begin(1, 10);
	CHECK_FALSE(sessions.GetGuild(1));
	sessions.SetGuild(1, 10, 0);
	CHECK(sessions.GetGuild(1) == 0);
	sessions.SetGuild(1, 10, Owls);
	CHECK(sessions.GetGuild(1) == Owls);
	CHECK(sessions.GetMembers(Owls) == Members{ 10 });

	sessions.SetGuild(1, 10, Bears);
	CHECK(sessions.GetMembers(Owls).empty());
	CHECK(sessions.GetMembers(Bears) == Members{ 10 });
	sessions.SetGuild(1, 10, 0);
	CHECK(sessions.GetMembers(Bears).empty());
	CHECK(sessions.GetMembers(0).empty());
}

TEST_CASE("A guild that arrives late is ignored", "[guild]")
{
	GuildSessions sessions;
	sessions.SetGuild(1, 10, Owls);
	CHECK(sessions.GetMembers(Owls).empty());

	// The session plays another character meanwhile.
	sessions.Begin(1, 10);
	sessions.SetGuild(1, 10, Owls);
	sessions.Begin(1, 11);
	CHECK(sessions.GetMembers(Owls).empty());
	sessions.SetGuild(1, 10, Owls);
	CHECK_FALSE(sessions.GetGuild(1));
	CHECK(sessions.GetMembers(Owls).empty());
}

TEST_CASE("An older session of a character ends without the newer one", "[guild]")
{
	GuildSessions sessions;
	sessions.Begin(1, 10);
	sessions.SetGuild(1, 10, Owls);
	sessions.Begin(2, 10);
	sessions.SetGuild(2, 10, Owls);
	CHECK(sessions.GetMembers(Owls) == Members{ 10 });
	sessions.Remove(1);
	CHECK(sessions.GetMembers(Owls) == Members{ 10 });
	CHECK(sessions.GetGuild(2) == Owls);
	sessions.Remove(2);
	sessions.Remove(2);
	CHECK(sessions.GetMembers(Owls).empty());
}

TEST_CASE("The workers of a guild are forgotten with its last member here", "[guild]")
{
	GuildSessions sessions;
	sessions.SetWorkers(Owls, { 1, 2 });
	CHECK(sessions.GetWorkers(Owls).empty());

	sessions.Begin(1, 10);
	sessions.SetGuild(1, 10, Owls);
	sessions.Begin(2, 11);
	sessions.SetGuild(2, 11, Owls);
	sessions.SetWorkers(Owls, { 1, 2 });
	sessions.Remove(1);
	CHECK(sessions.GetWorkers(Owls) == Workers{ 1, 2 });

	// Hearing the same again changes nothing.
	sessions.SetGuild(2, 11, Owls);
	CHECK(sessions.GetWorkers(Owls) == Workers{ 1, 2 });

	sessions.Remove(2);
	sessions.Begin(1, 10);
	sessions.SetGuild(1, 10, Owls);
	CHECK(sessions.GetWorkers(Owls).empty());
}

TEST_CASE("Positions of guild mates are gathered from all workers", "[guild]")
{
	MessageBusFixture f;
	const InstanceId instance = InstanceId::from_string("47183823-2574-4bfd-b411-99ed177d3e43").value();
	for (const WorkerId worker : { WorkerId(1), WorkerId(2) })
	{
		f.bus.Answer<FindGuildPositions>(Endpoint::Worker(worker), [worker, instance](Endpoint, const FindGuildPositions& request, const std::function<void(GuildPositions)>& answer)
		{
			CHECK(request.guild == Owls);
			CHECK(request.map == 3);
			CHECK(request.instance == instance);
			answer({ { { worker * 10u, "Mate", 1.5f, -2.5f } } });
		});
	}

	int calls = 0;
	std::vector<GuildPosition> positions;
	const auto gather = [&](const Workers& workers)
	{
		GatherGuildPositions(f.bus, Endpoint::Worker(1), workers, { Owls, 3, instance }, [&](std::vector<GuildPosition> found)
		{
			++calls;
			positions = std::move(found);
		});
		f.Deliver();
	};

	SECTION("All answer")
	{
		gather({ 1, 2 });
		CHECK(calls == 1);
		REQUIRE(positions.size() == 2);
		CHECK(positions[0].character == 10);
		CHECK(positions[1].character == 20);
		CHECK(positions[1].name == "Mate");
		CHECK(positions[1].x == 1.5f);
		CHECK(positions[1].z == -2.5f);
	}

	SECTION("One does not answer")
	{
		f.bus.Handle<GuildPositions>(Endpoint::Worker(3), [](Endpoint, const GuildPositions&) {});
		gather({ 1, 3, 2 });
		f.now += DefaultRequestLimit;
		f.bus.Update();
		f.Deliver();
		CHECK(calls == 1);
		CHECK(positions.size() == 2);
	}

	SECTION("There is nobody to ask")
	{
		gather({});
		CHECK(calls == 1);
		CHECK(positions.empty());
	}
}
