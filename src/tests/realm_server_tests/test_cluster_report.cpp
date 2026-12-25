// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "closing_fixture.h"
#include "message_bus_fixture.h"

#include "realm_server/cluster_report.h"
#include "realm_server/services/placement/cluster_description.h"

#include "nlohmann/json.hpp"

using namespace mmo;
using json = nlohmann::json;

namespace
{
	struct ReportFixture : ClosingFixture
	{
		MessageBusFixture messages;
		ClusterReport report;

		/// How often placement was asked, and whether it answers.
		uint32 asked = 0;
		bool isAnswering = true;

		explicit ReportFixture(const uint32 maxShards = 2)
			: ClosingFixture(10, maxShards)
			, report(messages.bus,
				[](const NodeId node) { return ClusterNode{ node == NodeA ? "ALPHA" : "BETA", node == NodeA }; },
				[](const uint32 mapId) { return ClusterMap{ mapId == Crypt ? "Crypt" : "Alestia", mapId == Crypt }; },
				[this]() { return now; })
		{
			messages.bus.Answer<DescribeCluster>(Endpoint::Service(ServiceId::Placement), [this](Endpoint, const DescribeCluster&, const std::function<void(ClusterDescription)>& answer)
			{
				++asked;
				if (isAnswering)
				{
					answer(MakeClusterDescription(*service));
				}
			});
		}

		json Read()
		{
			json result;
			report.Get([&result](const String* text)
			{
				REQUIRE(text);
				result = json::parse(*text);
			});
			messages.Deliver();
			return result;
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
	// Not in the report, but GET /nodes names them.
	std::vector<uint64> inDungeon;
	messages.bus.Request(Endpoint::Rest(), Endpoint::Service(ServiceId::Placement), DescribeCluster(), [&inDungeon](const std::optional<ClusterDescription>& answer)
	{
		REQUIRE(answer);
		inDungeon = answer->nodes[0].dungeonPlayers;
	});
	messages.Deliver();
	CHECK(inDungeon == std::vector<uint64>{ 1 });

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

TEST_CASE_METHOD(ReportFixture, "Several callers share one request", "[cluster_report]")
{
	std::vector<String> texts;
	const auto get = [this, &texts]() { report.Get([&texts](const String* text) { texts.push_back(text ? *text : "nothing"); }); };
	get();
	get();
	get();
	CHECK(texts.empty());
	messages.Deliver();
	CHECK(asked == 1);
	REQUIRE(texts.size() == 3);
	CHECK(texts[0] == texts[2]);
	CHECK(texts[0] != "nothing");
}

TEST_CASE_METHOD(ReportFixture, "An answer that an order has overtaken is not given to those who ask after it", "[cluster_report]")
{
	std::vector<uint32> players;
	const auto get = [this, &players]()
	{
		report.Get([&players](const String* text) { players.push_back(json::parse(*text)["nodes"][0]["players"].get<uint32>()); });
	};
	get();
	// Placement has answered, but the answer is still on its way.
	messages.queue.front()();
	messages.queue.pop_front();
	REQUIRE(asked == 1);
	REQUIRE(service->PlaceInDungeon(1, Crypt, GenerateInstanceId(), NodeA));
	report.Invalidate();
	get();

	// The old answer arrives. Whoever asks now waits for the new one.
	messages.queue.front()();
	messages.queue.pop_front();
	REQUIRE(players == std::vector<uint32>{ 0 });
	get();
	messages.Deliver();
	CHECK(asked == 2);
	CHECK(players == std::vector<uint32>{ 0, 1, 1 });
	CHECK(Read()["nodes"][0]["players"] == 1);
	CHECK(asked == 2);
}

TEST_CASE_METHOD(ReportFixture, "Without an answer of placement there is no report", "[cluster_report]")
{
	isAnswering = false;
	bool hasFailed = false;
	report.Get([&hasFailed](const String* text) { hasFailed = !text; });
	messages.Deliver();
	CHECK_FALSE(hasFailed);
	messages.now += DefaultRequestLimit;
	messages.bus.Update();
	messages.Deliver();
	CHECK(hasFailed);

	isAnswering = true;
	CHECK(Read()["nodes"].size() == 2);
}

TEST_CASE_METHOD(ReportFixture, "The report shows languages and login queues", "[cluster_report]")
{
	// Two shards take 20 players each, whoever comes after that waits.
	for (uint64 guid = 1; link.requested.empty() || logins.size() < 45; ++guid)
	{
		PlacementRequest request = Request(guid);
		request.locale = guid % 2 == 0 ? LocaleIndex::deDE : LocaleIndex::enGB;
		service->PlaceAtLogin(request, [this, guid](const LoginResult& result) { logins.insert_or_assign(guid, result); });
		for (const auto& requested : std::vector(link.requested))
		{
			service->OnShardOpened(requested.id);
		}
	}

	const json cluster = Read();
	CHECK(cluster["queues"] == json::array({ { { "map", Alestia }, { "length", 5 } } }));
	uint32 germans = 0;
	uint32 britons = 0;
	for (const json& shard : cluster["shards"])
	{
		germans += shard["languages"].value("deDE", 0);
		britons += shard["languages"].value("enGB", 0);
	}
	CHECK(germans == 20);
	CHECK(britons == 20);
}

TEST_CASE_METHOD(ReportFixture, "A node that is no longer registered leaves the report", "[cluster_report][admin]")
{
	const auto isListed = [this]()
	{
		const json nodes = Read()["nodes"];
		return std::any_of(nodes.begin(), nodes.end(), [](const json& node) { return node["name"] == "GAMMA"; });
	};
	report.AddRegisteredNode("GAMMA");
	CHECK(isListed());
	report.RemoveRegisteredNode("GAMMA");
	CHECK_FALSE(isListed());
	report.AddRegisteredNode("GAMMA");
	CHECK(isListed());
}
