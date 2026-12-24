// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/dungeon_exit.h"

#include "game/traversal.h"
#include "math/math_utils.h"

using namespace mmo;

namespace
{
	proto::AreaTriggerEntry& AddTrigger(proto::Project& project, const uint32 id, const uint32 map, const float x)
	{
		auto* trigger = project.areaTriggers.add(id);
		trigger->set_name("Trigger");
		trigger->set_map(map);
		trigger->set_x(x);
		trigger->set_y(10.0f);
		trigger->set_z(0.0f);
		trigger->set_radius(3.0f);
		trigger->set_on_enter_trigger(1);
		return *trigger;
	}
}

TEST_CASE("The place outside a dungeon is in front of the portal, not in it", "[dungeon_exit]")
{
	proto::Project project;
	AddTrigger(project, 1, 0, 100.0f);

	// The character has walked into the portal, which reaches from 97 to 103.
	const float facing = 0.0f;
	const Vector3 forward = FacingToDirection(Radian(facing));
	const Vector3 center(100.0f, 10.0f, 0.0f);
	const Vector3 inside = center - forward * 2.5f;

	const DungeonExit exit = StepOutOfTriggers(project.areaTriggers, { 0, inside, facing });
	CHECK((exit.position - center).GetLength() > 3.5f);
	CHECK((exit.position - center).GetLength() < 5.0f);
	CHECK((exit.position - inside).Dot(forward) < 0.0f);
	CHECK(exit.position.y == Approx(10.0f));
	CHECK(exit.facing == Approx(facing));

	// Nothing to do for a trigger on another map, one without an effect and one far away.
	CHECK(StepOutOfTriggers(project.areaTriggers, { 7, inside, facing }).position == inside);
	const Vector3 farAway(0.0f, 10.0f, 0.0f);
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, farAway, facing }).position == farAway);
	project.areaTriggers.getById(1)->clear_on_enter_trigger();
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, inside, facing }).position == inside);
}

TEST_CASE("In a huge trigger the place stays where it is", "[dungeon_exit]")
{
	proto::Project project;
	AddTrigger(project, 1, 0, 100.0f).set_radius(200.0f);
	const Vector3 inside(100.0f, 10.0f, 0.0f);
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, inside, 0.0f }).position == inside);
}
