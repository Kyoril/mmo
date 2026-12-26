// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "memory_hub_database.h"

#include "realm_server/hub_records.h"

using namespace mmo;

namespace
{
	struct RecordsFixture : MemoryHubDatabaseFixture
	{
		std::unique_ptr<HubRecords> records;

		/// The next process.
		HubRecords& Start(const bool isTakingOver = true)
		{
			records = std::make_unique<HubRecords>(hubDatabase, isTakingOver);
			records->Load();
			CHECK_FALSE(records->IsLoaded());
			RunDatabase();
			return *records;
		}
	};
}

TEST_CASE("Every start of the hub has later links", "[hub_records]")
{
	RecordsFixture f;
	const uint64 first = f.Start().GetFirstLink();
	CHECK(f.records->IsLoaded());
	CHECK(first > 0);
	CHECK(f.Start().GetFirstLink() >= first + (uint64(1) << 32));
}

TEST_CASE("The hub gives no number out again", "[hub_records]")
{
	RecordsFixture f;
	f.Start();
	CHECK(f.records->GetNextNumber(LinkKind::Worker) == 1);
	CHECK(f.records->GetNextNumber(LinkKind::Node) == 1);
	f.records->OnJoined({ LinkKind::Worker, 7, "W1" });
	f.records->OnJoined({ LinkKind::Node, 3, "N1" });
	f.records->OnLost(LinkKind::Worker, 7);
	f.Start();
	CHECK(f.records->GetNextNumber(LinkKind::Worker) == 8);
	CHECK(f.records->GetNextNumber(LinkKind::Node) == 4);

	// Workers have small numbers. After tens of thousands of processes they begin again.
	f.records->OnJoined({ LinkKind::Worker, std::numeric_limits<WorkerId>::max() - 1, "W1" });
	f.records->OnJoined({ LinkKind::Node, std::numeric_limits<WorkerId>::max() - 1, "N1" });
	f.Start();
	CHECK(f.records->GetNextNumber(LinkKind::Worker) == 1);
	CHECK(f.records->GetNextNumber(LinkKind::Node) == std::numeric_limits<WorkerId>::max());
}

TEST_CASE("The next hub knows who was logged in", "[hub_records]")
{
	RecordsFixture f;
	f.Start();
	f.records->OnJoined({ LinkKind::Worker, 1, "W1" });
	f.records->OnJoined({ LinkKind::Worker, 2, "W2" });
	f.records->OnJoined({ LinkKind::Node, 1, "N1" });
	f.records->OnLost(LinkKind::Worker, 1);
	f.RunDatabase();
	f.database.state.shutdownAt = 77;
	CHECK(f.records->GetLastState().members.empty());

	SECTION("It takes over")
	{
		f.Start();
		CHECK(f.records->GetLastState().members == std::vector<HubMember>{ { LinkKind::Worker, 2, "W2" }, { LinkKind::Node, 1, "N1" } });
		CHECK(f.records->GetLastState().shutdownAt == 77);
	}
	SECTION("A new process with the name replaces the one before")
	{
		f.records->OnJoined({ LinkKind::Worker, 3, "W2" });
		f.Start();
		CHECK(f.records->GetLastState().members == std::vector<HubMember>{ { LinkKind::Node, 1, "N1" }, { LinkKind::Worker, 3, "W2" } });
	}
	SECTION("A realm of one process takes nobody over")
	{
		f.Start(false);
		CHECK(f.records->GetLastState().members.empty());
		CHECK(f.records->GetLastState().shutdownAt == 0);
		f.RunDatabase();
		f.Start();
		CHECK(f.records->GetLastState().members.empty());
	}
	SECTION("Without anybody the realm starts afresh")
	{
		f.records->OnLost(LinkKind::Worker, 2);
		f.records->OnLost(LinkKind::Node, 1);
		f.Start();
		CHECK(f.records->GetLastState().shutdownAt == 0);
		f.RunDatabase();
		CHECK(f.database.state.shutdownAt == 0);
	}
}

TEST_CASE("The hub does not start without its numbers", "[hub_records]")
{
	RecordsFixture f;
	f.database.isBroken = true;
	HubRecords records{ f.hubDatabase, true };
	records.Load();
	CHECK_THROWS(f.RunDatabase());
	CHECK_FALSE(records.IsLoaded());
}
