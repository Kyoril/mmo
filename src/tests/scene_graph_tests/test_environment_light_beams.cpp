// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "client_data/project.h"
#include "scene_graph/environment_profile.h"
#include "scene_graph/environment_profile_proto.h"
#include "scene_graph/environment_state.h"

using namespace mmo;

TEST_CASE("A profile without light beam fields uses the engine defaults", "[environment]")
{
	const EnvironmentProfile defaults = EnvironmentProfile::MakeDefault();
	const EnvironmentProfile loaded = LoadEnvironmentProfile(proto_client::EnvironmentProfile());

	CHECK(loaded.lightBeamStrength == Approx(defaults.lightBeamStrength));
	CHECK(loaded.lightBeamWidth == Approx(defaults.lightBeamWidth));
	CHECK(loaded.canopyHazeDensity == Approx(defaults.canopyHazeDensity));

	// The renderer starts with the same values, before any profile is applied
	CHECK(defaults.lightBeamStrength == Approx(LightBeamParameters().strength));
	CHECK(defaults.lightBeamWidth == Approx(LightBeamParameters().width));
	CHECK(defaults.lightPatchStrength == Approx(LightBeamParameters().patchStrength));

	const EnvironmentState noon = EvaluateEnvironment(loaded, 0.5f);
	CHECK(noon.lightBeams.hazeColor.z > noon.lightBeams.hazeColor.x);
	CHECK(noon.lightBeams.hazeDensity > 0.0f);
}

TEST_CASE("Light beam fields load clamped from the profile record", "[environment]")
{
	proto_client::EnvironmentProfile record;
	record.set_light_beam_strength(100.0f);
	record.set_light_beam_width(0.0f);
	record.set_canopy_haze_density(-1.0f);

	const EnvironmentProfile profile = LoadEnvironmentProfile(record);
	CHECK(profile.lightBeamStrength == Approx(LightBeamParameters::MaxStrength));
	CHECK(profile.lightBeamWidth == Approx(LightBeamParameters::MinWidth));
	CHECK(profile.canopyHazeDensity == Approx(0.0f));
}

TEST_CASE("Light patches follow the beams until a zone gives them a strength of their own", "[environment]")
{
	proto_client::EnvironmentProfile record;
	record.set_light_beam_strength(0.4f);
	CHECK(EvaluateEnvironment(LoadEnvironmentProfile(record), 0.5f).lightBeams.patchStrength == Approx(0.4f));

	record.set_light_patch_strength(1.2f);
	const EnvironmentState state = EvaluateEnvironment(LoadEnvironmentProfile(record), 0.5f);
	CHECK(state.lightBeams.strength == Approx(0.4f));
	CHECK(state.lightBeams.patchStrength == Approx(1.2f));

	record.set_light_patch_strength(0.0f);
	CHECK(LoadEnvironmentProfile(record).lightPatchStrength == Approx(0.0f));

	record.set_light_patch_strength(100.0f);
	CHECK(LoadEnvironmentProfile(record).lightPatchStrength == Approx(LightBeamParameters::MaxStrength));
}

TEST_CASE("The canopy haze curve gives the colour and scales the density", "[environment]")
{
	proto_client::EnvironmentProfile record;
	record.set_canopy_haze_density(0.01f);
	proto_client::ColorCurveKey* key = record.mutable_canopy_haze()->add_key();
	key->set_time(0.5f);
	key->set_r(0.1f);
	key->set_g(0.2f);
	key->set_b(0.3f);
	key->set_a(2.0f);

	const EnvironmentState state = EvaluateEnvironment(LoadEnvironmentProfile(record), 0.5f);
	CHECK(state.lightBeams.hazeColor.x == Approx(0.1f));
	CHECK(state.lightBeams.hazeColor.y == Approx(0.2f));
	CHECK(state.lightBeams.hazeColor.z == Approx(0.3f));
	CHECK(state.lightBeams.hazeDensity == Approx(0.02f));
}

TEST_CASE("Light beams blend between zones without rescaling the pattern", "[environment]")
{
	EnvironmentState a;
	EnvironmentState b;
	a.lightBeams = { 1.0f, 1.0f, Vector3(0.0f, 0.2f, 0.4f), 0.0f, 0.4f };
	b.lightBeams = { 3.0f, 4.0f, Vector3(0.2f, 0.2f, 0.0f), 0.01f, 1.2f };

	const LightBeamParameters early = LerpEnvironment(a, b, 0.25f).lightBeams;
	CHECK(early.strength == Approx(0.75f));
	CHECK(early.patchStrength == Approx(0.3f));
	CHECK(early.width == Approx(1.0f));
	CHECK(early.hazeColor.x == Approx(0.05f));
	CHECK(early.hazeColor.z == Approx(0.3f));
	CHECK(early.hazeDensity == Approx(0.0025f));

	// A width in between would slide the whole pattern across the world while the zones blend. It steps instead, and
	// the light is out at that moment.
	CHECK(LerpEnvironment(a, b, 0.75f).lightBeams.width == Approx(4.0f));
	CHECK(LerpEnvironment(a, b, 0.5f).lightBeams.strength == Approx(0.0f));
	CHECK(LerpEnvironment(a, b, 0.5f).lightBeams.patchStrength == Approx(0.0f));

	b.lightBeams.width = a.lightBeams.width;
	CHECK(LerpEnvironment(a, b, 0.5f).lightBeams.strength == Approx(2.0f));
	CHECK(LerpEnvironment(a, b, 0.5f).lightBeams.patchStrength == Approx(0.8f));
}
