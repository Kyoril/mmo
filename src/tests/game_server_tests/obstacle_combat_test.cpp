// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Fights with something in the way, in a world with a nav mesh and a door that has collision: a creature gives
// up a victim its paths do not lead to and one behind a closed door, no swing goes through a closed door, doors
// close by themselves, and Charge does not run around a fence.

#include "catch.hpp"

#include "../nav_mesh_tests/synthetic_nav_map.h"

#include "game_server/ai/creature_ai.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "game/spell.h"
#include "game/spell_target_map.h"
#include "base/chunk_writer.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "binary_io/stream_sink.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "math/aabb_tree.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/classes.pb.h"
#include "asio/io_service.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 PlayerTemplate = 1;
	constexpr uint32 MonsterTemplate = 2;
	constexpr uint32 MonsterEntryId = 1;
	constexpr uint32 DoorEntryId = 1;
	constexpr uint32 DoorDisplayId = 1;
	constexpr uint32 DoorLock = 3;
	constexpr uint32 RangeId = 1;
	constexpr float SpellRange = 20.0f;
	constexpr uint32 OpenDoorSpellId = 1;
	constexpr uint32 ChargeSpellId = 2;
	constexpr const char* DoorMesh = "Door.hmsh";

	/// The nav mesh has one tile of this size with its corner in the origin.
	constexpr float TileSize = test_nav::TileSize;
	constexpr float Middle = TileSize * 0.5f;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	/// Remembers what became of the swings.
	class SwingWatcher final : public NetUnitWatcherS
	{
	public:
		std::vector<AttackSwingEvent> events;

		bool HasSeen(const AttackSwingEvent event) const { return std::find(events.begin(), events.end(), event) != events.end(); }

		void OnAttackSwingEvent(const AttackSwingEvent error) override { events.push_back(error); }

		void OnTeleport(uint32, const Vector3&, const Radian&) override {}
		void OnXpLog(uint32) override {}
		void OnSpellDamageLog(uint64, uint32, uint8, DamageFlags, const proto::SpellEntry&, uint32) override {}
		void OnNonSpellDamageLog(uint64, uint32, DamageFlags) override {}
		void OnEnvironmentalDamageLog(uint64, uint32, EnvironmentalDamageType) override {}
		void OnSpeedChangeApplied(MovementType, float, uint32) override {}
		void OnRootChanged(bool, uint32) override {}
		void OnStunChanged(bool, uint32) override {}
		void OnSleepChanged(bool, uint32) override {}
		void OnFearChanged(bool, uint32) override {}
		void OnDisorientChanged(bool, uint32) override {}
		void OnPendingCharge(float, uint32) override {}
		void OnLevelUp(uint32, int32, int32, const std::array<int32, MaxAttributes>&, int32, int32) override {}
		void OnSpellModChanged(SpellModType, uint8, SpellModOp, int32) override {}
		void OnProficiencyChanged(uint32, bool) override {}
		void OnReviveOffer(uint64, uint32, uint32, uint32, const Vector3&, const Radian&) override {}
	};

	/// The tile that holds the test, split into quads that can be walked on where isFloor says so.
	test_nav::TileBuilder Floor(const int32 cols, const int32 rows, std::function<bool(int32, int32)> isFloor)
	{
		return [cols, rows, isFloor = std::move(isFloor)](const int32 x, const int32 y) -> std::optional<std::vector<uint8>>
		{
			if (x != 512 || y != 512)
			{
				return std::nullopt;
			}
			return test_nav::BuildGridTile(x, y, cols, rows, [&isFloor](const int32 col, const int32 row) { return static_cast<uint16>(isFloor(col, row) ? 1 : 0); }, false);
		};
	}

	struct ObstacleFixture
	{
		test_nav::SyntheticNavMap files;
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		SwingWatcher swings;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;
		proto::ClassEntry* classEntry = nullptr;
		proto::RaceEntry* raceEntry = nullptr;
		/// The world only points to its objects, so the fixture has to keep them alive.
		std::vector<std::shared_ptr<GameObjectS>> objects;

		explicit ObstacleFixture(test_nav::TileBuilder tiles = {})
			: files({ { 32, 32 } }, {}, std::move(tiles))
		{
			WriteDoorMesh();
			AddFaction(PlayerTemplate, MonsterTemplate);
			AddFaction(MonsterTemplate, PlayerTemplate);

			auto* monster = project.units.add(MonsterEntryId);
			monster->set_name("Boar");
			monster->set_minlevel(1);
			monster->set_maxlevel(1);
			monster->set_factiontemplate(MonsterTemplate);
			monster->set_malemodel(0);
			monster->set_femalemodel(0);
			monster->set_type(0);
			monster->set_family(0);
			monster->set_minlevelhealth(100000);
			monster->set_maxlevelhealth(100000);

			classEntry = project.classes.add(1);
			classEntry->set_powertype(proto::ClassEntry_PowerType_MANA);
			auto* levelValues = classEntry->add_levelbasevalues();
			levelValues->set_health(100000);
			levelValues->set_mana(100);
			for (int i = 0; i < 5; ++i)
			{
				levelValues->add_attributes(10);
			}
			classEntry->add_xptonextlevel(100000);
			raceEntry = project.races.add(1);
			raceEntry->set_name("Test Race");

			project.ranges.add(RangeId)->set_range(SpellRange);
			AddSpell(OpenDoorSpellId, spell_effects::OpenLock, spell_effect_targets::ObjectTarget)->set_miscvaluea(DoorLock);
			AddSpell(ChargeSpellId, spell_effects::Charge, spell_effect_targets::TargetEnemy);

			auto* display = project.objectDisplays.add(DoorDisplayId);
			display->set_name("Wall");
			display->set_filename(DoorMesh);

			auto* map = project.maps.add(0);
			map->set_name("Obstacle Test");
			map->set_directory(test_nav::SyntheticNavMap::Name);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
		}

		~ObstacleFixture()
		{
			io.stop();
		}

		void AddFaction(const uint32 id, const uint32 enemy)
		{
			auto* faction = project.factionTemplates.add(id);
			faction->set_name("Test");
			faction->set_flags(0);
			faction->set_faction(id);
			faction->add_enemies(enemy);
		}

		proto::SpellEffect* AddSpell(const uint32 id, const uint32 effectType, const uint32 target)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Spell");
			spell->set_rangetype(RangeId);
			spell->add_attributes(0);
			spell->add_attributes(0);
			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(effectType);
			effect->set_targeta(target);
			return effect;
		}

		/// A wall 6 wide and 4 high. A door stands turned by 90 degrees, so it blocks the way along x.
		static void WriteDoorMesh()
		{
			const std::vector<AABBTree::Vertex> vertices = { { -3.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, 0.0f }, { 3.0f, 4.0f, 0.0f }, { -3.0f, 4.0f, 0.0f } };
			AABBTree tree;
			tree.Build(vertices, { 0, 1, 2, 2, 1, 0, 0, 2, 3, 3, 2, 0 });

			std::vector<char> content;
			io::VectorSink contentSink{ content };
			io::Writer contentWriter{ contentSink };
			contentWriter << tree;

			const auto file = AssetRegistry::CreateNewFile(DoorMesh);
			REQUIRE(file);
			io::StreamSink sink{ *file };
			io::Writer writer{ sink };
			writer << io::write<uint32>(*MakeChunkMagic('COLL')) << io::write<uint32>(content.size()) << io::write_range(content);
		}

		std::shared_ptr<GamePlayerS> SpawnPlayer(const Vector3& position)
		{
			auto player = std::make_shared<GamePlayerS>(project, timers);
			player->Initialize();
			player->Set<uint64>(object_fields::Guid, 0x4000, false);
			player->SetClass(*classEntry);
			player->SetRace(*raceEntry);
			player->SetLevel(1);
			player->Set<uint32>(object_fields::FactionTemplate, PlayerTemplate);
			player->SetNetUnitWatcher(&swings);
			player->Relocate(position, Radian(0.0f));
			world->AddGameObject(*player);
			player->AddSpell(OpenDoorSpellId);
			player->AddSpell(ChargeSpellId);
			objects.push_back(player);
			return player;
		}

		std::shared_ptr<GameCreatureS> SpawnMonster(const Vector3& position)
		{
			auto creature = world->CreateCreature(*project.units.getById(MonsterEntryId), position, 0.0f, 0.0f);
			world->AddGameObject(*creature);
			objects.push_back(creature);
			return creature;
		}

		/// A closed door in the middle of the tile.
		std::shared_ptr<GameWorldObjectS> SpawnDoor(const uint32 autoCloseMs = 0)
		{
			auto* entry = project.objects.add(DoorEntryId);
			entry->set_name("Door");
			entry->set_type(game_world_object_type::Door);
			entry->set_displayid(DoorDisplayId);
			entry->set_flags(0);
			entry->add_data(DoorLock);
			entry->add_data(0);
			entry->add_data(autoCloseMs);

			auto door = world->SpawnWorldObject(*entry, Vector3(Middle, 0.0f, Middle));
			world->AddGameObject(*door);
			objects.push_back(door);
			return door;
		}

		/// Wounds the monster and starts its fight with the player.
		void Pull(GameCreatureS& monster, GameUnitS& player)
		{
			monster.Damage(monster.GetMaxHealth() / 2, 0, &player, damage_type::MagicalAbility);
			REQUIRE(RunUntil([&] { return monster.IsInCombat() && monster.GetVictim() == &player; }));
		}

		/// Runs the io service until the condition holds or the generous limit is reached.
		template<typename Condition>
		bool RunUntil(Condition condition)
		{
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
			while (!condition() && std::chrono::steady_clock::now() < deadline)
			{
				io.restart();
				io.run_for(std::chrono::milliseconds(10));
			}
			return condition();
		}
	};

	/// Two floors with a gap between them that no path crosses.
	struct TwoIslandsFixture : ObstacleFixture
	{
		TwoIslandsFixture() : ObstacleFixture(Floor(3, 1, [](const int32 col, int32) { return col != 1; })) {}
	};

	/// A fence through the tile that can only be passed at its far end.
	struct FenceFixture : ObstacleFixture
	{
		FenceFixture() : ObstacleFixture(Floor(6, 6, [](const int32 col, const int32 row) { return row != 2 || col == 5; })) {}
	};
}

TEST_CASE_METHOD(TwoIslandsFixture, "A creature evades when no path leads to its victim", "[obstacle][unreachable_target]")
{
	const Vector3 home(TileSize / 6.0f, 0.0f, Middle);
	const auto player = SpawnPlayer(home + Vector3(2.0f, 0.0f, 0.0f));
	const auto monster = SpawnMonster(home);
	Pull(*monster, *player);

	// Well out of melee reach on the other floor
	player->Relocate(Vector3(TileSize * 5.0f / 6.0f, 0.0f, Middle), Radian(0.0f));
	CHECK(RunUntil([&] { return !monster->IsInCombat() && monster->GetHealth() == monster->GetMaxHealth(); }));
}

TEST_CASE_METHOD(ObstacleFixture, "A creature evades when a closed door is between it and a victim in melee reach", "[obstacle][door][unreachable_target]")
{
	const auto player = SpawnPlayer(Vector3(Middle + 3.0f, 0.0f, Middle));
	const auto monster = SpawnMonster(Vector3(Middle + 1.5f, 0.0f, Middle));
	SpawnDoor();
	Pull(*monster, *player);

	player->Relocate(Vector3(Middle - 1.5f, 0.0f, Middle), Radian(0.0f));
	CHECK(RunUntil([&] { return !monster->IsInCombat() && monster->GetHealth() == monster->GetMaxHealth(); }));
}

TEST_CASE_METHOD(ObstacleFixture, "No swing goes through a closed door", "[obstacle][door][swing_error]")
{
	const auto door = SpawnDoor();
	const auto player = SpawnPlayer(Vector3(Middle - 1.5f, 0.0f, Middle));
	const auto monster = SpawnMonster(Vector3(Middle + 1.5f, 0.0f, Middle));
	player->Relocate(player->GetPosition(), player->GetAngle(*monster));
	player->StartAttack(monster);

	REQUIRE(RunUntil([&] { return !swings.events.empty(); }));
	CHECK(swings.events == std::vector<AttackSwingEvent>{ attack_swing_event::NotInLineOfSight });
	CHECK(monster->GetHealth() == monster->GetMaxHealth());
	CHECK_FALSE(monster->IsInCombat());

	// It was the door: the same swing lands once it is open.
	door->SetObjectState(1);
	CHECK(RunUntil([&] { return swings.HasSeen(attack_swing_event::Success); }));
}

TEST_CASE_METHOD(ObstacleFixture, "A door opened by a spell frees the view and closes by itself", "[obstacle][door][open_lock]")
{
	const auto door = SpawnDoor(200);
	const auto player = SpawnPlayer(Vector3(Middle - 1.5f, 0.0f, Middle));
	const auto monster = SpawnMonster(Vector3(Middle + 6.0f, 0.0f, Middle));
	CHECK_FALSE(player->IsInLineOfSightOf(*monster));

	SpellTargetMap targetMap;
	targetMap.SetTargetMap(spell_cast_target_flags::Object);
	targetMap.SetObjectTarget(door->GetGuid());
	REQUIRE(player->CastSpell(targetMap, *project.spells.getById(OpenDoorSpellId), 0) == spell_cast_result::CastOkay);
	REQUIRE(door->IsOpen());
	CHECK(player->IsInLineOfSightOf(*monster));

	CHECK(RunUntil([&] { return !door->IsOpen(); }));
	CHECK_FALSE(player->IsInLineOfSightOf(*monster));
}

TEST_CASE_METHOD(FenceFixture, "Charge does not run around a fence to a target right behind it", "[obstacle][spell][charge][cast_result]")
{
	const float quad = TileSize / 6.0f;
	const auto player = SpawnPlayer(Vector3(quad * 0.5f, 0.0f, quad * 1.5f));
	const auto behindFence = SpawnMonster(Vector3(quad * 0.5f, 0.0f, quad * 3.5f));
	const auto thisSide = SpawnMonster(Vector3(quad * 2.5f, 0.0f, quad * 1.5f));

	const auto charge = [&](const GameCreatureS& target)
	{
		SpellTargetMap targetMap;
		targetMap.SetTargetMap(spell_cast_target_flags::Unit);
		targetMap.SetUnitTarget(target.GetGuid());
		return player->CastSpell(targetMap, *project.spells.getById(ChargeSpellId), 0);
	};

	REQUIRE(player->GetSquaredDistanceTo(behindFence->GetPosition(), true) < SpellRange * SpellRange);
	CHECK(charge(*behindFence) == spell_cast_result::FailedNoPath);
	CHECK(charge(*thisSide) == spell_cast_result::CastOkay);
}
