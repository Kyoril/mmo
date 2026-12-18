// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Object spawners used to ignore the isactive and respawn settings of their map entry, so an object
// could not be left to a trigger to spawn and a looted chest always came back. Together with the
// OnInstanceCreated event they decide what a new dungeon instance contains.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "game_server/world/world_object_spawner.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <chrono>
#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 ChestEntry = 1;
	constexpr uint32 CreatedTrigger = 7;
	constexpr uint32 EnterTrigger = 8;
	constexpr uint32 RespawnDelay = 20;

	/// Records the executed triggers and, like the real handler does for SetSpawnState, activates the chest.
	struct RecordingTriggerHandler final : ITriggerHandler
	{
		WorldInstanceManager* manager = nullptr;
		std::vector<uint32> executed;
		bool managerKnewInstance = false;

		void ExecuteTrigger(const proto::TriggerEntry& entry, TriggerContext context, uint32, bool) override
		{
			executed.push_back(entry.id());
			REQUIRE(context.world != nullptr);
			managerKnewInstance = manager->GetInstanceById(context.world->GetId()) == context.world;

			auto* spawner = context.world->FindObjectSpawner("Chest");
			REQUIRE(spawner != nullptr);
			spawner->SetState(true);
		}
	};

	struct SpawnerFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		RecordingTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		proto::MapEntry* map = nullptr;
		proto::ObjectSpawnEntry* spawn = nullptr;

		SpawnerFixture()
		{
			auto* object = project.objects.add(ChestEntry);
			object->set_name("Chest");
			object->set_type(game_world_object_type::Chest);
			object->set_displayid(0);
			object->set_factionid(0);

			// No map files exist for this directory: no nav mesh, no collision.
			map = project.maps.add(0);
			map->set_name("Object Spawner Test");
			map->set_directory("Worlds/__object_spawner_test__/__object_spawner_test__");

			spawn = map->add_objectspawns();
			spawn->set_name("Chest");
			spawn->set_objectentry(ChestEntry);
			spawn->set_respawndelay(RespawnDelay);
			spawn->set_state(0);
			spawn->mutable_location()->set_positionx(0.0f);
			spawn->mutable_location()->set_positiony(0.0f);
			spawn->mutable_location()->set_positionz(0.0f);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			triggerHandler.manager = manager.get();
		}

		~SpawnerFixture()
		{
			io.stop();
		}

		void AddInstanceTrigger(const uint32 id, const trigger_event::Type event)
		{
			auto* trigger = project.triggers.add(id);
			trigger->set_name("Trigger");
			trigger->add_newevents()->set_type(event);
			map->add_instance_triggers(id);
		}

		WorldObjectSpawner& CreateSpawner()
		{
			auto* spawner = manager->CreateInstance(0).FindObjectSpawner("Chest");
			REQUIRE(spawner != nullptr);
			return *spawner;
		}

		/// Takes the spawned chest out of the world, as emptying it does.
		static void Loot(const WorldObjectSpawner& spawner)
		{
			REQUIRE(spawner.getSpawnedObjects().size() == 1);
			const auto chest = spawner.getSpawnedObjects().front();
			chest->GetWorldInstance()->RemoveGameObject(*chest);
			REQUIRE(spawner.getSpawnedObjects().empty());
		}

		/// Runs the timers for well over the respawn delay.
		void RunPastRespawnDelay()
		{
			io.restart();
			io.run_for(std::chrono::milliseconds(RespawnDelay * 10));
		}
	};
}

TEST_CASE_METHOD(SpawnerFixture, "An active object spawner spawns with its instance", "[world_object][spawner]")
{
	CHECK(CreateSpawner().getSpawnedObjects().size() == 1);
}

TEST_CASE_METHOD(SpawnerFixture, "An inactive object spawner waits for its activation", "[world_object][spawner]")
{
	spawn->set_isactive(false);
	auto& spawner = CreateSpawner();

	RunPastRespawnDelay();
	CHECK(spawner.getSpawnedObjects().empty());

	spawner.SetState(true);
	CHECK(spawner.getSpawnedObjects().size() == 1);
}

TEST_CASE_METHOD(SpawnerFixture, "Deactivating an object spawner removes its objects for good", "[world_object][spawner]")
{
	spawn->set_maxcount(3);
	auto& spawner = CreateSpawner();
	REQUIRE(spawner.getSpawnedObjects().size() == 3);

	spawner.SetState(false);
	CHECK(spawner.getSpawnedObjects().empty());

	RunPastRespawnDelay();
	CHECK(spawner.getSpawnedObjects().empty());

	spawner.SetState(true);
	CHECK(spawner.getSpawnedObjects().size() == 3);
}

TEST_CASE_METHOD(SpawnerFixture, "A removed object respawns only if its spawner may respawn", "[world_object][spawner]")
{
	SECTION("respawn on")
	{
		auto& spawner = CreateSpawner();
		Loot(spawner);
		RunPastRespawnDelay();
		CHECK(spawner.getSpawnedObjects().size() == 1);
	}

	SECTION("respawn off")
	{
		spawn->set_respawn(false);
		auto& spawner = CreateSpawner();
		Loot(spawner);
		RunPastRespawnDelay();
		CHECK(spawner.getSpawnedObjects().empty());

		// Allowing it later catches up on the missing object.
		spawner.SetRespawn(true);
		RunPastRespawnDelay();
		CHECK(spawner.getSpawnedObjects().size() == 1);
	}
}

TEST_CASE_METHOD(SpawnerFixture, "Creating an instance raises OnInstanceCreated exactly once", "[world_object][spawner][trigger]")
{
	spawn->set_isactive(false);
	AddInstanceTrigger(CreatedTrigger, trigger_event::OnInstanceCreated);
	AddInstanceTrigger(EnterTrigger, trigger_event::OnPlayerEnterInstance);

	// The handler activates the chest, which only works once the spawners exist.
	const auto& spawner = CreateSpawner();

	CHECK(triggerHandler.executed == std::vector<uint32>{ CreatedTrigger });
	CHECK(triggerHandler.managerKnewInstance);
	CHECK(spawner.getSpawnedObjects().size() == 1);

	// Every further instance decides anew.
	CreateSpawner();
	CHECK(triggerHandler.executed == std::vector<uint32>{ CreatedTrigger, CreatedTrigger });
}
