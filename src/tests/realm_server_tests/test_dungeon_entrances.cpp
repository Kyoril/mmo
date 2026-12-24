// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/placement/dungeon_entrances.h"
#include "realm_server/services/placement/shard_directory.h"

#include "shared/proto_data/project.h"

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

TEST_CASE("A character is remembered outside its dungeon until it leaves", "[dungeon_entrances]")
{
	DungeonEntrances entrances;
	CHECK_FALSE(entrances.Find(1));

	entrances.Set(1, { 0, Vector3(5.0f, 6.0f, 7.0f), 1.5f });
	REQUIRE(entrances.Find(1));
	CHECK(entrances.Find(1)->mapId == 0);
	CHECK(entrances.Find(1)->position == Vector3(5.0f, 6.0f, 7.0f));
	CHECK(entrances.Find(1)->facing == Approx(1.5f));
	CHECK_FALSE(entrances.Find(2));

	entrances.Remove(1);
	CHECK_FALSE(entrances.Find(1));
}

TEST_CASE("A character gets out of the dungeon if its instance is gone", "[dungeon_entrances]")
{
	DungeonEntrances entrances;
	const InstanceId old = GenerateInstanceId();
	const InstanceId other = GenerateInstanceId();
	entrances.Set(1, { 0, Vector3(5.0f, 6.0f, 7.0f), 1.5f });

	// On the way into the dungeon the character stands at its beginning.
	CHECK_FALSE(entrances.FindIfInstanceIsGone(1, other, true));

	entrances.SetInstance(1, old);
	CHECK_FALSE(entrances.FindIfInstanceIsGone(1, old, true));
	CHECK(entrances.FindIfInstanceIsGone(1, old, false));
	CHECK(entrances.FindIfInstanceIsGone(1, InstanceId{}, false));

	// The group is in a new instance by now.
	CHECK(entrances.FindIfInstanceIsGone(1, other, true));

	// Nothing is known about this one, not even where it came from.
	entrances.SetInstance(2, old);
	CHECK_FALSE(entrances.FindIfInstanceIsGone(2, other, false));
}

TEST_CASE("The place outside a dungeon is in front of the portal, not in it", "[dungeon_entrances]")
{
	proto::Project project;
	AddTrigger(project, 1, 0, 100.0f);

	// The character has walked into the portal, which reaches from 97 to 103.
	const float facing = 0.0f;
	const Vector3 forward = FacingToDirection(Radian(facing));
	const Vector3 center(100.0f, 10.0f, 0.0f);
	const Vector3 inside = center - forward * 2.5f;

	const DungeonEntrance entrance = StepOutOfTriggers(project.areaTriggers, { 0, inside, facing });
	CHECK((entrance.position - center).GetLength() > 3.5f);
	CHECK((entrance.position - center).GetLength() < 5.0f);
	CHECK((entrance.position - inside).Dot(forward) < 0.0f);
	CHECK(entrance.position.y == Approx(10.0f));
	CHECK(entrance.facing == Approx(facing));

	// Nothing to do for a trigger on another map, one without an effect and one far away.
	CHECK(StepOutOfTriggers(project.areaTriggers, { 7, inside, facing }).position == inside);
	const Vector3 farAway(0.0f, 10.0f, 0.0f);
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, farAway, facing }).position == farAway);
	project.areaTriggers.getById(1)->clear_on_enter_trigger();
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, inside, facing }).position == inside);
}

TEST_CASE("In a huge trigger the place stays where it is", "[dungeon_entrances]")
{
	proto::Project project;
	AddTrigger(project, 1, 0, 100.0f).set_radius(200.0f);
	const Vector3 inside(100.0f, 10.0f, 0.0f);
	CHECK(StepOutOfTriggers(project.areaTriggers, { 0, inside, 0.0f }).position == inside);
}
