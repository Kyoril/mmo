// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/character_customization/character_height.h"
#include "game_server/objects/game_player_s.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/races.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include <limits>

using namespace mmo;

namespace
{
	/// A configuration which asks for a height, unchecked, like a client could send it. A type of
	/// its own because AvatarConfiguration cannot be returned by value (explicit copy constructor).
	struct Requested
	{
		explicit Requested(const float scale)
		{
			configuration.scalarValues[character_height::PropertyGroupId] = scale;
		}

		operator const AvatarConfiguration&() const
		{
			return configuration;
		}

		AvatarConfiguration configuration;
	};
}

TEST_CASE("A race without height limits allows 85 to 120 percent", "[character_height]")
{
	const proto::RaceEntry race;
	const auto limits = character_height::GetLimits(race);

	CHECK(limits.min == Approx(0.85f));
	CHECK(limits.max == Approx(1.2f));
}

TEST_CASE("A requested height is forced into the limits of the race", "[character_height]")
{
	proto::RaceEntry race;
	const auto limits = character_height::GetLimits(race);

	CHECK(character_height::GetScale(Requested(1.1f), limits) == Approx(1.1f));
	CHECK(character_height::GetScale(Requested(0.1f), limits) == Approx(0.85f));
	CHECK(character_height::GetScale(Requested(50.0f), limits) == Approx(1.2f));
	CHECK(character_height::GetScale(Requested(-1.0f), limits) == Approx(0.85f));

	race.set_max_height_scale(1.05f);
	CHECK(character_height::GetScale(Requested(1.1f), character_height::GetLimits(race)) == Approx(1.05f));
}

TEST_CASE("A missing or not finite height is the default height", "[character_height]")
{
	const auto limits = character_height::GetLimits(proto::RaceEntry());

	CHECK(character_height::GetScale(AvatarConfiguration(), limits) == 1.0f);
	CHECK(character_height::GetScale(Requested(std::numeric_limits<float>::quiet_NaN()), limits) == 1.0f);
	CHECK(character_height::GetScale(Requested(std::numeric_limits<float>::infinity()), limits) == 1.0f);
}

TEST_CASE("Swapped height limits allow the default height only", "[character_height]")
{
	proto::RaceEntry race;
	race.set_min_height_scale(1.3f);
	race.set_max_height_scale(0.9f);

	CHECK(character_height::GetScale(Requested(1.2f), character_height::GetLimits(race)) == 1.0f);
}

TEST_CASE("The default height is not stored", "[character_height]")
{
	const auto limits = character_height::GetLimits(proto::RaceEntry());
	AvatarConfiguration configuration;
	configuration.scalarValues[character_height::PropertyGroupId] = 1.1f;
	configuration.chosenOptionPerGroup[1] = 2;

	character_height::SetScale(configuration, 1.0f, limits);
	CHECK(configuration.scalarValues.empty());
	CHECK(configuration.chosenOptionPerGroup.size() == 1);

	character_height::SetScale(configuration, 9.0f, limits);
	CHECK(configuration.scalarValues.at(character_height::PropertyGroupId) == Approx(1.2f));
}

TEST_CASE("A player gets the chosen height whichever of race and customization is set first", "[character_height]")
{
	proto::Project project;
	asio::io_service io;
	TimerQueue queue(io);

	proto::RaceEntry race;
	race.set_id(1);
	race.set_factiontemplate(0);

	GamePlayerS configuredFirst(project, queue);
	configuredFirst.Initialize();
	configuredFirst.SetConfiguration(Requested(1.15f));
	configuredFirst.SetRace(race);
	CHECK(configuredFirst.Get<float>(object_fields::Scale) == Approx(1.15f));

	GamePlayerS raceFirst(project, queue);
	raceFirst.Initialize();
	raceFirst.SetRace(race);
	CHECK(raceFirst.Get<float>(object_fields::Scale) == 1.0f);
	raceFirst.SetConfiguration(Requested(3.0f));
	CHECK(raceFirst.Get<float>(object_fields::Scale) == Approx(1.2f));
}

TEST_CASE("The height of a player does not change the melee reach", "[character_height]")
{
	proto::Project project;
	asio::io_service io;
	TimerQueue queue(io);

	proto::RaceEntry race;
	race.set_id(1);
	race.set_factiontemplate(0);

	GamePlayerS player(project, queue);
	player.Initialize();
	player.SetRace(race);
	const float reach = player.GetMeleeReach();

	player.SetConfiguration(Requested(1.2f));
	CHECK(player.Get<float>(object_fields::Scale) == Approx(1.2f));
	CHECK(player.GetMeleeReach() == Approx(reach));

	player.SetConfiguration(Requested(0.85f));
	CHECK(player.GetMeleeReach() == Approx(reach));
}
