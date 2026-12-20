// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A spawn point used to wait for the corpse of its creature to go (three minutes with loot) before it
// even started its respawn delay, which left crowded areas without creatures.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/creature_spawner.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <chrono>
#include <iostream>
#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 PreyEntry = 1;
	constexpr uint32 RespawnDelay = 20;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct RespawnFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		proto::MapEntry* map = nullptr;
		proto::UnitSpawnEntry* spawn = nullptr;
		proto::ClassEntry* classEntry = nullptr;
		proto::RaceEntry* raceEntry = nullptr;
		WorldInstance* world = nullptr;
		std::vector<std::shared_ptr<GamePlayerS>> players;
		uint64 nextPlayerGuid = 0x4000;

		RespawnFixture()
		{
			auto* factionTemplate = project.factionTemplates.add(1);
			factionTemplate->set_name("Test");
			factionTemplate->set_flags(0);
			factionTemplate->set_faction(1);

			auto* prey = project.units.add(PreyEntry);
			prey->set_name("Prey");
			prey->set_minlevel(1);
			prey->set_maxlevel(1);
			prey->set_factiontemplate(1);
			prey->set_malemodel(0);
			prey->set_femalemodel(0);
			prey->set_type(0);
			prey->set_family(0);
			prey->set_minlevelhealth(100);
			prey->set_maxlevelhealth(100);

			classEntry = project.classes.add(1);
			classEntry->set_powertype(proto::ClassEntry_PowerType_MANA);
			auto* levelValues = classEntry->add_levelbasevalues();
			levelValues->set_health(100);
			levelValues->set_mana(100);
			for (int i = 0; i < 5; ++i)
			{
				levelValues->add_attributes(10);
			}
			classEntry->add_xptonextlevel(100000);

			raceEntry = project.races.add(1);
			raceEntry->set_name("Test Race");

			// No map files exist for this directory: no nav mesh, no collision.
			map = project.maps.add(0);
			map->set_name("Respawn Test");
			map->set_directory("Worlds/__respawn_test__/__respawn_test__");
			spawn = AddSpawn("Prey", Vector3::Zero);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
		}

		~RespawnFixture()
		{
			io.stop();
		}

		proto::UnitSpawnEntry* AddSpawn(const String& name, const Vector3& position)
		{
			auto* entry = map->add_unitspawns();
			entry->set_name(name);
			entry->set_unitentry(PreyEntry);
			entry->set_respawndelay(RespawnDelay);
			entry->set_positionx(position.x);
			entry->set_positiony(position.y);
			entry->set_positionz(position.z);
			return entry;
		}

		CreatureSpawner& CreateSpawner()
		{
			world = &manager->CreateInstance(0);
			auto* spawner = world->FindCreatureSpawner("Prey");
			REQUIRE(spawner != nullptr);
			return *spawner;
		}

		void SpawnPlayers(const size_t count, const Vector3& position)
		{
			for (size_t i = 0; i < count; ++i)
			{
				auto player = std::make_shared<GamePlayerS>(project, timers);
				player->Initialize();
				player->Set<uint64>(object_fields::Guid, nextPlayerGuid++, false);
				player->SetClass(*classEntry);
				player->SetRace(*raceEntry);
				player->SetLevel(1);
				player->Relocate(position, Radian(0.0f));
				world->AddGameObject(*player);
				players.push_back(std::move(player));
			}
		}

		static std::shared_ptr<GameCreatureS> Kill(const CreatureSpawner& spawner)
		{
			REQUIRE(spawner.FindPrimaryCreature() != nullptr);
			auto creature = std::static_pointer_cast<GameCreatureS>(spawner.FindPrimaryCreature()->shared_from_this());
			REQUIRE(creature->IsAlive());
			creature->Damage(creature->GetHealth(), 0, nullptr, damage_type::MagicalAbility);
			REQUIRE_FALSE(creature->IsAlive());
			return creature;
		}

		static size_t CountAlive(const CreatureSpawner& spawner)
		{
			size_t alive = 0;
			for (const auto& creature : spawner.GetCreatures())
			{
				alive += creature->IsAlive() ? 1 : 0;
			}
			return alive;
		}

		/// Runs the timers for well over the respawn delay, and then everything that is due by now: on a
		/// busy machine a single world update can use up the whole time before the respawn gets its turn.
		void RunPastRespawnDelay()
		{
			io.restart();
			io.run_for(std::chrono::milliseconds(RespawnDelay * 10));
			io.restart();
			io.poll();
		}
	};
}

TEST_CASE_METHOD(RespawnFixture, "Few players wait for the corpse to go", "[respawn][spawner]")
{
	auto& spawner = CreateSpawner();
	SpawnPlayers(5, Vector3(5.0f, 0.0f, 0.0f));
	const auto corpse = Kill(spawner);

	RunPastRespawnDelay();
	CHECK(CountAlive(spawner) == 0);
	CHECK(spawner.FindPrimaryCreature() == corpse.get());

	world->RemoveGameObject(*corpse);
	RunPastRespawnDelay();
	CHECK(CountAlive(spawner) == 1);
	CHECK(spawner.GetCreatures().size() == 1);
}

TEST_CASE_METHOD(RespawnFixture, "A crowd gets the next creature next to the corpse", "[respawn][spawner]")
{
	auto& spawner = CreateSpawner();
	SpawnPlayers(6, Vector3(5.0f, 0.0f, 0.0f));
	const auto corpse = Kill(spawner);

	RunPastRespawnDelay();
	CHECK(spawner.GetCreatures().size() == 2);
	CHECK(CountAlive(spawner) == 1);
	REQUIRE(spawner.FindPrimaryCreature() != nullptr);
	CHECK(spawner.FindPrimaryCreature()->IsAlive());

	// The corpse going away does not bring another one
	world->RemoveGameObject(*corpse);
	RunPastRespawnDelay();
	CHECK(spawner.GetCreatures().size() == 1);
	CHECK(CountAlive(spawner) == 1);
}

TEST_CASE_METHOD(RespawnFixture, "Only living, visible players close by make a crowd", "[respawn][spawner]")
{
	auto& spawner = CreateSpawner();
	SpawnPlayers(5, Vector3(5.0f, 0.0f, 0.0f));

	SECTION("too far away")
	{
		SpawnPlayers(10, Vector3(200.0f, 0.0f, 0.0f));
	}

	SECTION("dead")
	{
		SpawnPlayers(1, Vector3(5.0f, 0.0f, 0.0f));
		players.back()->Set<uint32>(object_fields::Health, 0);
	}

	SECTION("invisible game master")
	{
		SpawnPlayers(1, Vector3(5.0f, 0.0f, 0.0f));
		players.back()->SetGmInvisible(true);
	}

	Kill(spawner);
	RunPastRespawnDelay();
	CHECK(CountAlive(spawner) == 0);
}

TEST_CASE_METHOD(RespawnFixture, "Some spawn points ignore crowds", "[respawn][spawner]")
{
	SECTION("dynamic respawn off")
	{
		spawn->set_dynamic_respawn(false);
	}

	SECTION("no respawn at all")
	{
		spawn->set_respawn(false);
	}

	SECTION("dungeon")
	{
		map->set_instancetype(proto::MapEntry_MapInstanceType_DUNGEON);
	}

	auto& spawner = CreateSpawner();
	SpawnPlayers(20, Vector3(5.0f, 0.0f, 0.0f));
	Kill(spawner);
	RunPastRespawnDelay();
	CHECK(CountAlive(spawner) == 0);
}

TEST_CASE_METHOD(RespawnFixture, "Every creature of a spawn point is replaced once", "[respawn][spawner]")
{
	spawn->set_maxcount(3);
	auto& spawner = CreateSpawner();
	SpawnPlayers(20, Vector3(5.0f, 0.0f, 0.0f));
	REQUIRE(CountAlive(spawner) == 3);

	Kill(spawner);
	Kill(spawner);
	RunPastRespawnDelay();
	CHECK(CountAlive(spawner) == 3);
	CHECK(spawner.GetCreatures().size() == 5);
}

TEST_CASE_METHOD(RespawnFixture, "A replaced corpse without loot goes soon", "[respawn][spawner]")
{
	auto& spawner = CreateSpawner();
	SpawnPlayers(20, Vector3(5.0f, 0.0f, 0.0f));
	const auto corpse = Kill(spawner);

	SECTION("nothing to loot")
	{
		RunPastRespawnDelay();
		CHECK(corpse->GetDespawnTimerEnd() <= GetAsyncTimeMs() + 5000);
	}

	SECTION("still lootable")
	{
		corpse->AddFlag<uint32>(object_fields::Flags, unit_flags::Lootable);
		RunPastRespawnDelay();
		CHECK(corpse->GetDespawnTimerEnd() > GetAsyncTimeMs() + 20000);
	}
}

TEST_CASE_METHOD(RespawnFixture, "Respawning can be switched off and on again", "[respawn][spawner]")
{
	auto& spawner = CreateSpawner();
	const auto corpse = Kill(spawner);
	spawner.SetRespawn(false);
	world->RemoveGameObject(*corpse);
	RunPastRespawnDelay();
	REQUIRE(spawner.GetCreatures().empty());

	SECTION("respawn state")
	{
		spawner.SetRespawn(true);
		RunPastRespawnDelay();
		CHECK(CountAlive(spawner) == 1);
	}

	SECTION("activation spawns right away")
	{
		spawner.SetState(false);
		spawner.SetState(true);
		CHECK(CountAlive(spawner) == 1);
		RunPastRespawnDelay();
		CHECK(spawner.GetCreatures().size() == 1);
	}
}

// Not part of a normal run: bin/Release/game_server_tests "[respawn_perf]"
TEST_CASE_METHOD(RespawnFixture, "Cost of counting players", "[.][respawn_perf]")
{
	constexpr int Spawners = 430;
	constexpr int Rounds = 200;
	CreateSpawner();

	const auto measure = [this](const char* label, const bool refresh)
	{
		uint64 sum = 0;
		std::chrono::nanoseconds total{ 0 };
		for (int round = 0; round < Rounds; ++round)
		{
			if (refresh)
			{
				// Joining a player does not refresh the snapshot, so measure the same work directly
				PlayerDensityGrid grid(respawn_pace::PlayerRadius);
				const auto start = std::chrono::steady_clock::now();
				for (const auto& player : players)
				{
					const auto* unit = world->FindObjectByGuid(player->GetGuid());
					grid.Add(unit->GetPosition());
				}
				total += std::chrono::steady_clock::now() - start;
				sum += grid.CountNear(Vector3::Zero, 20);
				continue;
			}

			const auto start = std::chrono::steady_clock::now();
			for (int i = 0; i < Spawners; ++i)
			{
				sum += world->CountPlayersNear(Vector3(static_cast<float>(i % 20) * 60.0f, 0.0f, static_cast<float>(i / 20) * 60.0f));
			}
			total += std::chrono::steady_clock::now() - start;
		}
		std::cout << label << ", " << players.size() << " players: "
			<< std::chrono::duration<double, std::micro>(total).count() / Rounds << " us (" << sum << ")" << std::endl;
	};

	for (int i = 0; i < 1000; ++i)
	{
		SpawnPlayers(1, Vector3(static_cast<float>(i % 40) * 30.0f, 0.0f, static_cast<float>(i / 40) * 48.0f));
	}
	measure("430 spawn points ask once", false);
	measure("one snapshot", true);
}
