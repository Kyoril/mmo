// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/world/hazard_field.h"
#include "shared/proto_data/area_triggers.pb.h"

#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 BurnSpell = 77;

	proto::AreaTriggerEntry& AddTrigger(proto::AreaTriggers& triggers, const uint32 map, const Vector3& center)
	{
		auto* entry = triggers.add_entry();
		entry->set_id(triggers.entry_size());
		entry->set_name("Trigger");
		entry->set_map(map);
		entry->set_x(center.x);
		entry->set_y(center.y);
		entry->set_z(center.z);
		return *entry;
	}

	void AddFire(proto::AreaTriggers& triggers, const uint32 map, const Vector3& center, const float radius)
	{
		auto& entry = AddTrigger(triggers, map, center);
		entry.set_radius(radius);
		entry.set_hazard_spell(BurnSpell);
		entry.set_hazard_interval(1000);
	}
}

TEST_CASE("Only area triggers with a hazard spell on the own map become hazards", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(10.0f, 1.0f, 10.0f), 1.0f);
	AddFire(triggers, 1, Vector3(20.0f, 1.0f, 20.0f), 1.0f);
	AddTrigger(triggers, 0, Vector3(30.0f, 1.0f, 30.0f)).set_radius(5.0f);
	AddTrigger(triggers, 0, Vector3(40.0f, 1.0f, 40.0f)).set_hazard_spell(BurnSpell);

	HazardField field;
	CHECK(field.IsEmpty());
	field.Build(triggers, 0);

	CHECK(field.GetCount() == 1);
	REQUIRE(field.Find(Vector3(10.5f, 1.0f, 10.0f)) != nullptr);
	CHECK(field.Find(Vector3(10.5f, 1.0f, 10.0f))->spellId == BurnSpell);
	CHECK(field.Find(Vector3(11.5f, 1.0f, 10.0f)) == nullptr);
	CHECK(field.Find(Vector3(10.0f, 4.0f, 10.0f)) == nullptr);
	CHECK(field.Find(Vector3(20.0f, 1.0f, 20.0f)) == nullptr);
	CHECK(field.Find(Vector3(30.0f, 1.0f, 30.0f)) == nullptr);
}

TEST_CASE("A hazard is found from every grid cell it reaches into", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 2.0f);

	auto& box = AddTrigger(triggers, 0, Vector3(-96.0f, 0.0f, 64.0f));
	box.set_box_x(80.0f);
	box.set_box_y(4.0f);
	box.set_box_z(2.0f);
	box.set_box_o(0.785398f);
	box.set_hazard_spell(BurnSpell);

	HazardField field;
	field.Build(triggers, 0);

	for (const float x : { -1.0f, 1.0f })
	{
		for (const float z : { -1.0f, 1.0f })
		{
			CHECK(field.Find(Vector3(x, 0.0f, z)) != nullptr);
		}
	}

	// Both ends of the turned box: exactly one of its diagonals lies inside.
	const bool rising = field.Find(Vector3(-96.0f + 27.0f, 0.0f, 64.0f + 27.0f)) && field.Find(Vector3(-96.0f - 27.0f, 0.0f, 64.0f - 27.0f));
	const bool falling = field.Find(Vector3(-96.0f + 27.0f, 0.0f, 64.0f - 27.0f)) && field.Find(Vector3(-96.0f - 27.0f, 0.0f, 64.0f + 27.0f));
	CHECK(rising != falling);
}

TEST_CASE("Standing in a hazard hurts at once and then on every interval", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 1.0f);

	HazardField field;
	field.Build(triggers, 0);

	// Checks come every 500 ms plus some server tick jitter; the beat must stay at one per second.
	std::vector<GameTime> hurtAt;
	for (GameTime now = 10000; now < 20000; now += 510)
	{
		if (field.Check(1, Vector3::Zero, now) == BurnSpell)
		{
			hurtAt.push_back(now);
		}
	}

	REQUIRE(hurtAt.size() == 10);
	CHECK(hurtAt.front() == 10000);
}

TEST_CASE("Dancing in and out of a hazard does not hurt more often", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 1.0f);

	HazardField field;
	field.Build(triggers, 0);

	const Vector3 outside(5.0f, 0.0f, 0.0f);
	CHECK(field.Check(1, Vector3::Zero, 1000) == BurnSpell);
	CHECK(field.Check(1, outside, 1200) == 0);
	CHECK(field.Check(1, Vector3::Zero, 1400) == 0);

	// Another player has a beat of their own.
	CHECK(field.Check(2, Vector3::Zero, 1400) == BurnSpell);

	// Long gone: forgotten, and hurt at once on the next visit.
	CHECK(field.Check(1, outside, 2500) == 0);
	CHECK(field.GetTrackedPlayerCount() == 1);
	CHECK(field.Check(1, Vector3::Zero, 2600) == BurnSpell);

	field.Forget(1);
	field.Forget(2);
	CHECK(field.GetTrackedPlayerCount() == 0);
}

TEST_CASE("Missed beats are not made up for", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 1.0f);

	HazardField field;
	field.Build(triggers, 0);

	CHECK(field.Check(1, Vector3::Zero, 1000) == BurnSpell);
	CHECK(field.Check(1, Vector3::Zero, 9000) == BurnSpell);
	CHECK(field.Check(1, Vector3::Zero, 9500) == 0);
	CHECK(field.Check(1, Vector3::Zero, 10000) == BurnSpell);
}
