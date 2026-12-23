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

	REQUIRE(field.GetHazards().size() == 1);
	const Hazard& hazard = field.GetHazards().front();
	CHECK(hazard.spellId == BurnSpell);
	CHECK(hazard.interval == 1000);
	CHECK(hazard.reach == Approx(1.0f));
	CHECK(IsInsideVolume(hazard.volume, Vector3(10.5f, 1.0f, 10.0f)));
	CHECK_FALSE(IsInsideVolume(hazard.volume, Vector3(11.5f, 1.0f, 10.0f)));
	CHECK_FALSE(IsInsideVolume(hazard.volume, Vector3(10.0f, 4.0f, 10.0f)));
}

TEST_CASE("The reach of a box hazard covers its corners", "[hazard]")
{
	proto::AreaTriggers triggers;
	auto& box = AddTrigger(triggers, 0, Vector3(-96.0f, 0.0f, 64.0f));
	box.set_box_x(6.0f);
	box.set_box_y(4.0f);
	box.set_box_z(8.0f);
	box.set_box_o(0.785398f);
	box.set_hazard_spell(BurnSpell);

	HazardField field;
	field.Build(triggers, 0);

	REQUIRE(field.GetHazards().size() == 1);
	CHECK(field.GetHazards().front().reach == Approx(5.0f));
	CHECK(field.GetHazards().front().interval == HazardField::DefaultInterval);
}

TEST_CASE("Standing in a hazard hurts at once and then on every interval", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 1.0f);

	HazardField field;
	field.Build(triggers, 0);
	const Hazard& fire = field.GetHazards().front();

	// Checks come every 500 ms plus some server tick jitter; the beat must stay at one per second.
	std::vector<GameTime> hurtAt;
	for (GameTime now = 10000; now < 20000; now += 510)
	{
		if (field.Touch(1, fire, now))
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
	const Hazard& fire = field.GetHazards().front();

	CHECK(field.Touch(1, fire, 1000));
	field.ForgetExpired(1200);
	CHECK_FALSE(field.Touch(1, fire, 1400));

	// Another player has a beat of their own.
	CHECK(field.Touch(2, fire, 1400));

	// Long gone: forgotten, and hurt at once on the next visit.
	field.ForgetExpired(2100);
	CHECK(field.GetTrackedPlayerCount() == 1);
	CHECK(field.Touch(1, fire, 2600));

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
	const Hazard& fire = field.GetHazards().front();

	CHECK(field.Touch(1, fire, 1000));
	CHECK(field.Touch(1, fire, 9000));
	CHECK_FALSE(field.Touch(1, fire, 9500));
	CHECK(field.Touch(1, fire, 10000));
}

TEST_CASE("Overlapping hazards share one beat", "[hazard]")
{
	proto::AreaTriggers triggers;
	AddFire(triggers, 0, Vector3(0.0f, 0.0f, 0.0f), 1.0f);
	AddFire(triggers, 0, Vector3(0.5f, 0.0f, 0.0f), 1.0f);

	HazardField field;
	field.Build(triggers, 0);
	REQUIRE(field.GetHazards().size() == 2);

	CHECK(field.Touch(1, field.GetHazards()[0], 1000));
	CHECK_FALSE(field.Touch(1, field.GetHazards()[1], 1000));
}
