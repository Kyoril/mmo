// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Charge follows the nav mesh path to its target. With the target right behind a fence that path
// can lead all the way around it, so the cast is refused when the path is much longer than the
// spell range.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/spells/charge_path.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "game/spell.h"
#include "game/spell_target_map.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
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
}

TEST_CASE("The path length covers every segment from the start position", "[spell][charge]")
{
	const Vector3 start(0.0f, 0.0f, 0.0f);

	CHECK(GetPathLength(start, {}) == Approx(0.0f));
	CHECK(GetPathLength(start, { Vector3(10.0f, 0.0f, 0.0f) }) == Approx(10.0f));

	// A path that repeats its start position has the same length as one that does not
	CHECK(GetPathLength(start, { start, Vector3(10.0f, 0.0f, 0.0f), Vector3(10.0f, 0.0f, 5.0f) }) == Approx(15.0f));
	CHECK(GetPathLength(start, { Vector3(10.0f, 0.0f, 0.0f), Vector3(10.0f, 0.0f, 5.0f) }) == Approx(15.0f));
}

TEST_CASE("A charge path may exceed the spell range by half of it", "[spell][charge]")
{
	const Vector3 start(0.0f, 0.0f, 0.0f);
	constexpr float range = 20.0f;

	CHECK(IsChargePathInRange(start, { Vector3(20.0f, 0.0f, 0.0f) }, range));
	CHECK(IsChargePathInRange(start, { Vector3(0.0f, 0.0f, 29.9f) }, range));
	CHECK_FALSE(IsChargePathInRange(start, { Vector3(0.0f, 0.0f, 30.1f) }, range));

	// Around a fence: the end is close, the way there is not
	CHECK_FALSE(IsChargePathInRange(start, { Vector3(-20.0f, 0.0f, 0.0f), Vector3(-20.0f, 0.0f, 10.0f), Vector3(5.0f, 0.0f, 10.0f) }, range));

	// No range means no limit
	CHECK(IsChargePathInRange(start, { Vector3(500.0f, 0.0f, 0.0f) }, 0.0f));
}

TEST_CASE("Charge is refused without a path to the target", "[spell][charge][cast_result]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	Universe universe{ io, timers };
	IdGenerator<uint64> objectIds{ 1 };
	NullTriggerHandler triggerHandler;

	for (uint32 id = 1; id <= 2; ++id)
	{
		auto* faction = project.factionTemplates.add(id);
		faction->set_name("Test");
		faction->set_flags(0);
		faction->set_faction(id);
		faction->add_enemies(3 - id);

		auto* unit = project.units.add(id);
		unit->set_name("Unit");
		unit->set_minlevel(3);
		unit->set_maxlevel(3);
		unit->set_factiontemplate(id);
		unit->set_malemodel(0);
		unit->set_femalemodel(0);
		unit->set_type(0);
		unit->set_family(0);
		unit->set_minlevelhealth(100);
		unit->set_maxlevelhealth(100);
	}

	project.ranges.add(1)->set_range(20.0f);

	const auto addSpell = [&project](const uint32 id, const uint32 effectType)
	{
		auto* spell = project.spells.add(id);
		spell->set_name("Spell");
		spell->set_rangetype(1);
		spell->add_attributes(0);
		spell->add_attributes(0);
		auto* effect = spell->add_effects();
		effect->set_index(0);
		effect->set_type(effectType);
		effect->set_targeta(spell_effect_targets::TargetEnemy);
		return spell;
	};
	const auto* charge = addSpell(1, spell_effects::Charge);
	const auto* dummy = addSpell(2, spell_effects::Dummy);

	// No map files exist for this directory, so there is no nav mesh and never a path.
	auto* map = project.maps.add(0);
	map->set_name("Charge Path Test");
	map->set_directory("Worlds/__charge_path_test__/__charge_path_test__");

	ConditionMgr conditionMgr(project.conditions);
	WorldInstanceManager manager(io, universe, project, objectIds, triggerHandler, conditionMgr);
	WorldInstance& world = manager.CreateInstance(0);

	auto caster = world.CreateCreature(*project.units.getById(1), Vector3(0.0f, 0.0f, 0.0f), 0.0f, 0.0f);
	world.AddGameObject(*caster);
	auto victim = world.CreateCreature(*project.units.getById(2), Vector3(10.0f, 0.0f, 0.0f), 0.0f, 0.0f);
	world.AddGameObject(*victim);

	SpellTargetMap targetMap;
	targetMap.SetTargetMap(spell_cast_target_flags::Unit);
	targetMap.SetUnitTarget(victim->GetGuid());

	CHECK(caster->CastSpell(targetMap, *charge, 0, false, 0, true) == spell_cast_result::FailedNoPath);

	// Spells that do not move the caster need no path
	CHECK(caster->CastSpell(targetMap, *dummy, 0, false, 0, true) == spell_cast_result::CastOkay);

	io.stop();
}
