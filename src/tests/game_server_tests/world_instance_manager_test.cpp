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

#include <memory>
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
	CHECK(manager->GetInstanceByMap(0) == nullptr);

	manager->DestroyAllInstances();
	CHECK(destroyed.size() == 2);
}
