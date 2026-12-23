// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "closing_fixture.h"

#include "realm_server/cluster_report.h"

#include "nlohmann/json.hpp"

using namespace mmo;
using json = nlohmann::json;

namespace
{
	struct ReportFixture : ClosingFixture
	{
		ClusterReport report;

		explicit ReportFixture(const uint32 maxShards = 2)
			: ClosingFixture(10, maxShards)
			, report(*service,
				[](const NodeId node) { return ClusterNode{ node == NodeA ? "ALPHA" : "BETA", node == NodeA }; },
				[](const uint32 mapId) { return ClusterMap{ mapId == Crypt ? "Crypt" : "Alestia", mapId == Crypt }; },
				[this]() { return now; })
		{
		}

		json Read()
		{
			return json::parse(report.Get());
		}
	};

	struct SingleShardFixture : ReportFixture
	{
		SingleShardFixture()
			: ReportFixture(1)
		{
		}
	};
}

TEST_CASE_METHOD(ReportFixture, "The report shows nodes, shards and dungeons", "[cluster_report]")
{
	OpenShards(2);
	const InstanceId dungeon = GenerateInstanceId();
	REQUIRE(service->PlaceInDungeon(1, Crypt, dungeon, NodeA));
	service->OnShardOpened(dungeon);
	service->OnInstanceCountChanged(NodeA, 3);
	REQUIRE_FALSE(service->CloseShard(a, 5 * Minute));

	const json cluster = Read();
	CHECK(cluster["limits"] == json({ { "maxShardsPerMap", 2 }, { "softLimit", 10 }, { "hardLimit", 20 }, { "autoMerge", false }, { "closeCountdown", 600 } }));

	REQUIRE(cluster["nodes"].size() == 2);
	const json& node = cluster["nodes"][0];
	CHECK(node["name"] == "ALPHA");
	CHECK(node["state"] == "active");
	CHECK(node["direct"] == true);
	CHECK(node["players"] == 1);
	CHECK(node["capacity"] == 1000);
	CHECK(node["maps"] == json({ Alestia, Crypt }));
	CHECK(node["instances"] == json::array({ { { "id", dungeon.to_string() }, { "map", Crypt }, { "players", 1 } } }));
	CHECK(node["unknownInstances"] == 1);
	CHECK(cluster["nodes"][1]["instances"] == json::array());

	REQUIRE(cluster["shards"].size() == 2);
	for (const json& shard : cluster["shards"])
	{
		const bool isClosing = shard["id"] == a.to_string();
		CHECK(shard["map"] == Alestia);
		CHECK(shard["players"] == 0);
		CHECK(shard["state"] == (isClosing ? "draining" : "open"));
		CHECK(shard.contains("closesIn") == isClosing);
		if (isClosing)
		{
			CHECK(shard["closesIn"] == 300);
		}
	}
	CHECK(cluster["queues"] == json::array());
	CHECK(cluster["maps"] == json::array({
		{ { "id", Alestia }, { "name", "Alestia" }, { "dungeon", false } },
		{ { "id", Crypt }, { "name", "Crypt" }, { "dungeon", true } } }));
}

TEST_CASE_METHOD(SingleShardFixture, "With one shard per map the report has no player limits", "[cluster_report]")
{
	const json limits = Read()["limits"];
	CHECK(limits["maxShardsPerMap"] == 1);
	CHECK(limits["softLimit"].is_null());
	CHECK(limits["hardLimit"].is_null());
}

TEST_CASE_METHOD(ReportFixture, "Registered nodes that are not connected are offline", "[cluster_report]")
{
	report.AddRegisteredNode("ALPHA");
	report.AddRegisteredNode("GAMMA");

	const json nodes = Read()["nodes"];
	REQUIRE(nodes.size() == 3);
	CHECK(nodes[0]["name"] == "ALPHA");
	CHECK(nodes[0]["state"] == "active");
	CHECK(nodes[2] == json({ { "name", "GAMMA" }, { "state", "offline" } }));
}

TEST_CASE_METHOD(ReportFixture, "The report is calculated at most every five seconds", "[cluster_report]")
{
	const auto playersOnA = [this]() { return Read()["nodes"][0]["players"].get<uint32>(); };

	CHECK(playersOnA() == 0);
	REQUIRE(service->PlaceInDungeon(1, Crypt, GenerateInstanceId(), NodeA));
	now += 5 * Second - 1;
	CHECK(playersOnA() == 0);
	now += 1;
	CHECK(playersOnA() == 1);

	REQUIRE(service->PlaceInDungeon(2, Crypt, GenerateInstanceId(), NodeA));
	CHECK(playersOnA() == 1);
	report.Invalidate();
	CHECK(playersOnA() == 2);
}
