// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Despawning a unit drops its auras while the unit still points at its world, and every aura that
// ends queues an object update for its owner. The world used to clear the unit's queued update
// before that, so the raw pointer was queued again and outlived the unit: the next world update
// read freed memory.

#include "catch.hpp"

#include "test_unit_factory.h"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "game/aura.h"
#include "game/spell.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct DespawnUpdateFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;
		proto::UnitEntry* unitEntry = nullptr;

		DespawnUpdateFixture()
		{
			test::AddDefaultAttributes(project);

			auto* faction = project.factionTemplates.add(1);
			faction->set_name("Test");
			faction->set_flags(0);
			faction->set_faction(1);

			unitEntry = project.units.add(1);
			unitEntry->set_name("Unit");
			unitEntry->set_minlevel(3);
			unitEntry->set_maxlevel(3);
			unitEntry->set_factiontemplate(1);
			unitEntry->set_malemodel(0);
			unitEntry->set_femalemodel(0);
			unitEntry->set_type(0);
			unitEntry->set_family(0);
			unitEntry->set_minlevelhealth(100);
			unitEntry->set_maxlevelhealth(100);

			// No map files exist for this directory: no nav mesh, no collision.
			auto* map = project.maps.add(0);
			map->set_name("Despawn Update Test");
			map->set_directory("Worlds/__despawn_update_test__/__despawn_update_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
		}

		~DespawnUpdateFixture()
		{
			io.stop();
		}
	};
}

TEST_CASE_METHOD(DespawnUpdateFixture, "A despawned unit with a stat aura leaves no queued update behind", "[world_instance][despawn]")
{
	// Declared before the unit: an AuraContainer holds its SpellEntry by reference.
	proto::SpellEntry spell = test::MakeSpell();
	spell.set_id(600);
	spell.set_baseid(600);
	spell.set_rank(1);
	auto* effect = spell.add_effects();
	effect->set_index(0);
	effect->set_type(spell_effects::ApplyAura);
	effect->set_aura(aura_type::ModStat);
	effect->set_miscvaluea(0);
	effect->set_basepoints(50);

	const auto unit = world->CreateCreature(*unitEntry, Vector3::Zero, 0.0f, 0.0f);
	world->AddGameObject(*unit);

	{
		// ApplyAura copies the pointer. The unit must be the only owner, or the aura outlives the
		// despawn here and ends too late to show the problem.
		auto aura = std::make_shared<AuraContainer>(*unit, unit->GetGuid(), spell, 30000, 0);
		aura->AddAuraEffect(*effect, 50);
		unit->ApplyAura(std::move(aura));
	}

	REQUIRE(unit->HasAuraSpell(600));
	REQUIRE(world->IsObjectUpdateQueued(*unit));

	world->RemoveGameObject(*unit);

	REQUIRE_FALSE(unit->HasAuraSpell(600));
	REQUIRE(unit->GetWorldInstance() == nullptr);
	CHECK_FALSE(world->IsObjectUpdateQueued(*unit));
}

TEST_CASE_METHOD(DespawnUpdateFixture, "A despawned unit without auras leaves no queued update behind", "[world_instance][despawn]")
{
	const auto unit = world->CreateCreature(*unitEntry, Vector3::Zero, 0.0f, 0.0f);
	world->AddGameObject(*unit);
	REQUIRE(world->IsObjectUpdateQueued(*unit));

	world->RemoveGameObject(*unit);

	CHECK_FALSE(world->IsObjectUpdateQueued(*unit));
}
