// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/gathering.h"

using namespace mmo;

namespace
{
	/// Notes what happens, in order: 0 for the opening, the number of a missing worker, and that of a missing node plus 100.
	struct GatheringFixture
	{
		GameTime now = 5000;
		std::vector<uint64> events;
		Gathering gathering;

		explicit GatheringFixture(const std::vector<HubMember>& expected = { { LinkKind::Worker, 1, "W1" }, { LinkKind::Worker, 2, "W2" }, { LinkKind::Node, 1, "N1" } })
			: gathering(expected, [this]() { return now; })
		{
			gathering.opened.connect([this]() { CHECK(gathering.IsOpen()); events.push_back(0); });
			gathering.workerMissing.connect([this](const WorkerId worker)
			{
				CHECK_FALSE(gathering.IsOpen());
				events.push_back(worker);
			});
			gathering.nodeMissing.connect([this](const NodeId node) { events.push_back(100 + node); });

			// Loading takes its time, and nobody can come back before the start.
			now += constants::OneHour;
			gathering.Update();
			CHECK_FALSE(gathering.IsOpen());
			CHECK(events.empty());
			gathering.Start();
		}

		void Pass(const GameTime time)
		{
			now += time;
			gathering.Update();
		}
	};

	using Events = std::vector<uint64>;
}

TEST_CASE("Without anybody to wait for the services open at once", "[gathering]")
{
	GatheringFixture f{ {} };
	CHECK(f.events == Events{ 0 });
	f.Pass(constants::OneHour);
	CHECK(f.events == Events{ 0 });
}

TEST_CASE("The services open with the last report", "[gathering]")
{
	GatheringFixture f;
	f.gathering.OnReported(LinkKind::Worker, 1);
	f.gathering.OnReported(LinkKind::Node, 1);
	CHECK(f.events.empty());

	SECTION("All come back")
	{
		f.gathering.OnReported(LinkKind::Worker, 2);
		CHECK(f.events == Events{ 0 });
		f.gathering.OnReported(LinkKind::Worker, 2);
	}
	SECTION("One is a new process with the name")
	{
		f.gathering.OnJoined(LinkKind::Worker, "W2");
		CHECK(f.events == Events{ 2, 0 });
	}
	const Events before = f.events;
	f.Pass(constants::OneHour);
	CHECK(f.events == before);
}

TEST_CASE("The services do not wait longer than thirty seconds", "[gathering]")
{
	GatheringFixture f;
	f.gathering.OnReported(LinkKind::Worker, 1);
	f.Pass(Gathering::Limit - 1);
	CHECK(f.events.empty());
	CHECK(f.gathering.IsAwaited(LinkKind::Worker, "W2", 2));
	f.Pass(1);
	CHECK(f.events == Events{ 2, 0 });
	CHECK_FALSE(f.gathering.IsAwaited(LinkKind::Worker, "W2", 2));

	// A world node may take longer.
	CHECK(f.gathering.IsAwaited(LinkKind::Node, "N1", 1));
	CHECK(f.gathering.GetAwaitedNodes() == std::vector<NodeId>{ 1 });

	SECTION("It comes back")
	{
		f.Pass(constants::OneSecond * 89);
		f.gathering.OnReported(LinkKind::Node, 1);
		f.Pass(constants::OneHour);
		CHECK(f.events == Events{ 2, 0 });
	}
	SECTION("It was restarted")
	{
		f.gathering.OnJoined(LinkKind::Node, "N1");
		CHECK(f.events == Events{ 2, 0, 101 });
	}
	SECTION("It stays away")
	{
		f.Pass(constants::OneSecond * 89);
		CHECK(f.events == Events{ 2, 0 });
		f.Pass(constants::OneSecond);
		CHECK(f.events == Events{ 2, 0, 101 });
		CHECK_FALSE(f.gathering.IsAwaited(LinkKind::Node, "N1", 1));
		CHECK(f.gathering.GetAwaitedNodes().empty());
		f.Pass(constants::OneHour);
		CHECK(f.events.size() == 3);
	}
}

TEST_CASE("Only the same process is awaited", "[gathering]")
{
	GatheringFixture f;
	CHECK(f.gathering.IsAwaited(LinkKind::Worker, "W1", 1));
	CHECK_FALSE(f.gathering.IsAwaited(LinkKind::Worker, "W1", 2));
	CHECK_FALSE(f.gathering.IsAwaited(LinkKind::Node, "W1", 1));
	CHECK_FALSE(f.gathering.IsAwaited(LinkKind::Worker, "W3", 3));

	// Somebody nobody knew says nothing about the others.
	f.gathering.OnJoined(LinkKind::Worker, "W3");
	f.gathering.OnJoined(LinkKind::Node, "W1");
	CHECK(f.events.empty());
	CHECK(f.gathering.IsAwaited(LinkKind::Worker, "W1", 1));
}
