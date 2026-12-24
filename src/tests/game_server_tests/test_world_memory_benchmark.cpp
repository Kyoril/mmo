// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "asio/io_service.hpp"
#include "base/heap_memory.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "game_server/condition_mgr.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "shared/proto_data/project.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#	include <Windows.h>
#	include <Psapi.h>
#	pragma comment(lib, "Psapi.lib")
#endif

using namespace mmo;

namespace
{
	/// Memory only this process has, in MB: what the system can not take back, unlike cached files.
	double GetPrivateMemory()
	{
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS_EX counters{};
		GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
		return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
#else
		std::ifstream status("/proc/self/status");
		std::string line;
		while (std::getline(status, line))
		{
			if (line.rfind("RssAnon:", 0) == 0)
			{
				return std::atof(line.c_str() + 8) / 1024.0;
			}
		}
		return 0.0;
#endif
	}

	void Report(const std::string& what)
	{
		static double s_last = 0.0;
		const double now = GetPrivateMemory();
		std::printf("%-34s %8.1f MB  (%+.1f)\n", what.c_str(), now, now - s_last);
		std::fflush(stdout);
		s_last = now;
	}

	struct SilentTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};
}

// Hidden: prints how much memory maps and instances of the real game take, and whether it goes back
// when they close. Point MMO_NAV_BENCH_DIR at the nav data (data/editor/nav), MMO_WORLD_BENCH_DIR at
// the client data (data/client) and MMO_PROJECT_BENCH_DIR at the game data (data/editor/data), then run
// `game_server_tests "[.world_memory_benchmark]"`. Takes about half a minute. Compare Release builds.
TEST_CASE("World memory benchmark", "[.world_memory_benchmark]")
{
	const char* navDir = std::getenv("MMO_NAV_BENCH_DIR");
	const char* worldDir = std::getenv("MMO_WORLD_BENCH_DIR");
	const char* projectDir = std::getenv("MMO_PROJECT_BENCH_DIR");
	if (!navDir || !worldDir || !projectDir)
	{
		WARN("MMO_NAV_BENCH_DIR / MMO_WORLD_BENCH_DIR / MMO_PROJECT_BENCH_DIR not set, skipping");
		return;
	}

	MapLargeBlocksSeparately();
	Report("start");

	AssetRegistry::Initialize(navDir, {});
	AssetRegistry::AddArchivePackage(worldDir);

	proto::Project project;
	REQUIRE(project.load(projectDir));
	Report("game data");

	{
		asio::io_service io;
		TimerQueue timers{ io };
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		SilentTriggerHandler triggerHandler;
		ConditionMgr conditions{ project.conditions };
		WorldInstanceManager manager{ io, universe, project, objectIds, triggerHandler, conditions };

		// Map 0 is the open world, map 1 the Hollow Choir. A while in between, so that the nav pages
		// of the map are streamed in and its creatures walk around.
		std::vector<InstanceId> instances;
		for (const MapId map : { 0, 1, 1, 1 })
		{
			instances.push_back(manager.CreateInstance(map).GetId());
			io.run_for(std::chrono::seconds(map == 0 ? 6 : 2));
			Report("+ instance of map " + std::to_string(map));
		}

		// Longer than the manager waits before it gives memory back.
		while (instances.size() > 1)
		{
			manager.DestroyInstance(instances.back());
			instances.pop_back();
		}
		io.run_for(std::chrono::seconds(11));
		Report("dungeons closed");

		manager.DestroyInstance(instances.back());
		io.run_for(std::chrono::seconds(11));
		Report("map 0 closed");
	}

	AssetRegistry::Destroy();
}
