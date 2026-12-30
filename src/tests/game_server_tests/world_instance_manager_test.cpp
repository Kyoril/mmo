// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <vector>

using namespace mmo;

namespace
{
	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct InstanceManagerFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;

		InstanceManagerFixture()
		{
			// No map files exist for this directory: no nav mesh, no collision.
			auto* map = project.maps.add(0);
			map->set_name("Instance Test");
			map->set_directory("Worlds/__instance_test__/__instance_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
		}
	};
}

TEST_CASE_METHOD(InstanceManagerFixture, "DestroyAllInstances removes every instance and reports each", "[world_instance_manager]")
{
	const InstanceId first = manager->CreateInstance(0).GetId();
	const InstanceId second = manager->CreateInstance(0).GetId();

	std::vector<InstanceId> destroyed;
	manager->instanceDestroyed.connect([&](const InstanceId id)
	{
		// Listeners may still look at the instance.
		CHECK(manager->GetInstanceById(id) != nullptr);
		destroyed.push_back(id);
	});

	manager->DestroyAllInstances();

	CHECK(destroyed == std::vector<InstanceId>{ first, second });
	CHECK(manager->GetInstanceById(first) == nullptr);
	CHECK(manager->GetInstanceById(second) == nullptr);

	manager->DestroyAllInstances();
	CHECK(destroyed.size() == 2);
}

TEST_CASE_METHOD(InstanceManagerFixture, "An instance created with an id has it", "[world_instance_manager]")
{
	const InstanceId id = InstanceId::from_string("0b9b1f3a-6a7e-4a52-9d3c-6f0e0d4b2a11").value();
	std::vector<InstanceId> created;
	manager->instanceCreated.connect([&](const InstanceId instanceId) { created.push_back(instanceId); });

	const WorldInstance* instance = manager->CreateInstanceWithId(0, id);
	REQUIRE(instance != nullptr);
	CHECK(instance->GetId() == id);
	CHECK(instance->GetMapId() == 0);
	CHECK(manager->GetInstanceById(id) == instance);
	CHECK(created == std::vector<InstanceId>{ id });

	SECTION("a second one with the same id is refused")
	{
		CHECK(manager->CreateInstanceWithId(0, id) == nullptr);
		CHECK(manager->GetInstanceById(id) == instance);
		CHECK(created.size() == 1);
	}
}

TEST_CASE_METHOD(InstanceManagerFixture, "An instance needs an id and a known map", "[world_instance_manager]")
{
	const InstanceId id = InstanceId::from_string("0b9b1f3a-6a7e-4a52-9d3c-6f0e0d4b2a11").value();
	bool created = false;
	manager->instanceCreated.connect([&](InstanceId) { created = true; });

	CHECK(manager->CreateInstanceWithId(0, InstanceId{}) == nullptr);
	CHECK(manager->CreateInstanceWithId(99, id) == nullptr);
	CHECK(manager->GetInstanceById(id) == nullptr);
	CHECK_FALSE(created);
}

TEST_CASE_METHOD(InstanceManagerFixture, "An ordered instance opens once its map is loaded", "[world_instance_manager]")
{
	const InstanceId id = InstanceId::from_string("0b9b1f3a-6a7e-4a52-9d3c-6f0e0d4b2a11").value();
	std::optional<bool> result;
	const auto order = [&]() { manager->CreateInstanceWhenLoaded(0, id, [&result](const bool created) { result = created; }); };
	const auto runUntil = [this](const auto& isDone)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (!isDone() && std::chrono::steady_clock::now() < deadline)
		{
			io.run_one_for(std::chrono::milliseconds(100));
		}
	};

	SECTION("the order returns before the map is loaded")
	{
		order();
		CHECK_FALSE(result);
		CHECK(manager->GetInstanceById(id) == nullptr);

		runUntil([&result]() { return result.has_value(); });
		CHECK(result == true);
		CHECK(manager->GetInstanceById(id) != nullptr);
	}

	SECTION("a map that is loaded already needs no waiting")
	{
		manager->PrepareMap(0);
		runUntil([this]() { return manager->GetMapStaticData().IsReady("Worlds/__instance_test__/__instance_test__"); });
		order();
		CHECK(result == true);
		CHECK(manager->GetInstanceById(id) != nullptr);
	}

	SECTION("a withdrawn order opens nothing")
	{
		order();
		CHECK(manager->WithdrawInstance(id));
		CHECK_FALSE(manager->WithdrawInstance(id));

		runUntil([this]() { return manager->GetMapStaticData().IsReady("Worlds/__instance_test__/__instance_test__"); });
		io.run_for(std::chrono::milliseconds(100));
		CHECK_FALSE(result);
		CHECK(manager->GetInstanceById(id) == nullptr);
	}

	SECTION("an unknown map is refused at once")
	{
		manager->CreateInstanceWhenLoaded(99, id, [&result](const bool created) { result = created; });
		CHECK(result == false);
	}
}
