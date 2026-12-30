// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "game_common/world_entity_loader.h"
#include "game_server/world/server_collision_map.h"
#include "game_server/world/server_water_map.h"

#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <random>
#include <utility>
#include <vector>

using namespace mmo;

// Hidden: loads the server-side collision and water data of a real map and reports how long
// each took. Point MMO_NAV_BENCH_DIR at the nav data folder (data/editor/nav) and
// MMO_WORLD_BENCH_DIR at the client data folder (data/client), optionally MMO_NAV_BENCH_MAP at
// the map name (default "Development"), then run `game_server_tests "[.map_data_benchmark]"`.
TEST_CASE("Server map data load benchmark", "[.map_data_benchmark]")
{
	const char* navDir = std::getenv("MMO_NAV_BENCH_DIR");
	const char* worldDir = std::getenv("MMO_WORLD_BENCH_DIR");
	if (!navDir || !worldDir)
	{
		WARN("MMO_NAV_BENCH_DIR / MMO_WORLD_BENCH_DIR not set, skipping");
		return;
	}

	const char* mapNameEnv = std::getenv("MMO_NAV_BENCH_MAP");
	const std::string mapName = mapNameEnv ? mapNameEnv : "Development";

	AssetRegistry::Initialize(navDir, {});
	AssetRegistry::AddArchivePackage(worldDir);

	using ms = std::chrono::milliseconds;

	const auto t0 = std::chrono::steady_clock::now();
	ServerCollisionMap collision(mapName);
	const auto t1 = std::chrono::steady_clock::now();
	ServerWaterMap water(mapName);
	const auto t2 = std::chrono::steady_clock::now();

	std::cout << "collision map '" << mapName << "': " << std::chrono::duration_cast<ms>(t1 - t0).count() << " ms (loaded: " << collision.IsLoaded() << ")" << std::endl;
	std::cout << "water map '" << mapName << "': " << std::chrono::duration_cast<ms>(t2 - t1).count() << " ms (loaded: " << water.IsLoaded() << ")" << std::endl;

	// Rays as in a fight, around what stands in the world. The sums tell whether two versions give the same result.
	std::vector<Vector3> places;
	for (const std::string& file : AssetRegistry::ListFiles("Worlds/" + mapName + "/" + mapName + "/Entities/", "wobj"))
	{
		const auto stream = AssetRegistry::OpenFile(file);
		io::StreamSource source{ *stream };
		io::Reader reader{ source };
		WorldEntityLoader loader;
		if (loader.Read(reader))
		{
			places.push_back(loader.GetEntity().position);
		}
	}
	REQUIRE_FALSE(places.empty());

	std::mt19937 random(7);
	std::uniform_real_distribution<float> offset(-20.0f, 20.0f);
	std::vector<std::pair<Vector3, Vector3>> rays;
	for (int32 i = 0; i < 20000; ++i)
	{
		const Vector3& place = places[random() % places.size()];
		const auto point = [&]() { return place + Vector3(offset(random), offset(random) * 0.1f + 2.0f, offset(random)); };
		const Vector3 from = point();
		rays.emplace_back(from, point());
	}

	uint32 blocked = 0;
	const auto t3 = std::chrono::steady_clock::now();
	for (const auto& [from, to] : rays)
	{
		blocked += collision.LineOfSight(from, to) ? 0 : 1;
	}
	const auto t4 = std::chrono::steady_clock::now();
	uint32 blockedEx = 0;
	double hits = 0.0;
	for (const auto& [from, to] : rays)
	{
		Vector3 hit;
		blockedEx += collision.LineOfSightEx(from, to, hit) ? 0 : 1;
		hits += hit.x + hit.y * 3.0 + hit.z * 7.0;
	}
	const auto t5 = std::chrono::steady_clock::now();
	const auto perRay = [&rays](const auto duration) { return std::chrono::duration<double, std::micro>(duration).count() / static_cast<double>(rays.size()); };
	std::cout << "LineOfSight: " << perRay(t4 - t3) << " us, " << blocked << " blocked; LineOfSightEx: " << perRay(t5 - t4) << " us, " << blockedEx
		<< " blocked, sum of hits " << std::setprecision(17) << hits << std::endl;

	AssetRegistry::Destroy();
	CHECK(collision.IsLoaded());
}
