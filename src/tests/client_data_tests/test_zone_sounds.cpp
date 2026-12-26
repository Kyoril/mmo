// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "client_data/project.h"
#include "client_data/zone_sounds.h"

using namespace mmo;

namespace
{
	constexpr bool Day = false;
	constexpr bool Night = true;

	/// A forest with sounds of its own and a sub zone without any.
	struct Zones
	{
		proto_client::ZoneManager zones;
		proto_client::ZoneEntry* forest = nullptr;
		proto_client::ZoneEntry* village = nullptr;

		Zones()
		{
			forest = zones.add(1);
			forest->set_name("Forest");
			forest->set_music_sound(10);
			forest->set_ambience_sound(20);

			village = zones.add(2);
			village->set_name("Village");
			village->set_parentzone(1);
		}

		uint32 Music(const proto_client::ZoneEntry* zone, const bool night) const
		{
			return ResolveZoneSound(zones, zone, ZoneSoundSlot::Music, night);
		}

		uint32 Ambience(const proto_client::ZoneEntry* zone, const bool night) const
		{
			return ResolveZoneSound(zones, zone, ZoneSoundSlot::Ambience, night);
		}
	};
}

TEST_CASE("A zone without night sounds sounds the same at night", "[zone_sounds]")
{
	const Zones data;
	CHECK(data.Music(data.forest, Night) == 10);
	CHECK(data.Ambience(data.forest, Night) == 20);
	CHECK(data.Ambience(nullptr, Night) == 0);
}

TEST_CASE("Night sounds replace music and ambience independently and reach sub zones", "[zone_sounds]")
{
	Zones data;
	data.forest->set_night_ambience_sound(21);

	CHECK(data.Ambience(data.village, Day) == 20);
	CHECK(data.Ambience(data.village, Night) == 21);
	CHECK(data.Music(data.village, Night) == 10);

	data.forest->set_night_music_sound(11);
	CHECK(data.Music(data.village, Day) == 10);
	CHECK(data.Music(data.village, Night) == 11);
}

TEST_CASE("The own day sound of a sub zone beats the night sound of its parent", "[zone_sounds]")
{
	Zones data;
	data.forest->set_night_ambience_sound(21);
	data.village->set_ambience_sound(30);
	CHECK(data.Ambience(data.village, Night) == 30);
}

TEST_CASE("A zone that does not inherit is silent, by day and by night", "[zone_sounds]")
{
	Zones data;
	data.forest->set_night_ambience_sound(21);
	data.village->set_inherit_parent_audio(false);
	data.village->set_music_sound(12);

	CHECK(data.Music(data.village, Night) == 12);
	CHECK(data.Ambience(data.village, Day) == 0);
	CHECK(data.Ambience(data.village, Night) == 0);
}

TEST_CASE("Zones which are each other's parent do not hang the lookup", "[zone_sounds]")
{
	Zones data;
	data.forest->clear_ambience_sound();
	data.forest->set_parentzone(2);
	CHECK(data.Ambience(data.village, Night) == 0);
}
