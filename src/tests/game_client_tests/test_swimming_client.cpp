// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_client/breath_predictor.h"
#include "game_client/swim_pitch.h"

#include "catch.hpp"

using namespace mmo;

TEST_CASE("A swimmer follows the camera", "[swim_pitch]")
{
	CHECK(GetSwimPitch(Degree(-40.0f), false).GetValueDegrees() == Approx(-40.0f));
	CHECK(GetSwimPitch(Degree(30.0f), false).GetValueDegrees() == Approx(30.0f));
	CHECK(GetSwimPitch(Degree(-15.0f), false).GetValueDegrees() == Approx(-15.0f));
	CHECK(GetSwimPitch(Degree(-89.0f), false).GetValueDegrees() == Approx(-80.0f));
}

TEST_CASE("The usual view from above does not make a swimmer at the surface dive", "[swim_pitch]")
{
	CHECK(GetSwimPitch(Degree(-15.0f), true).GetValueDegrees() == Approx(0.0f));
	CHECK(GetSwimPitch(Degree(-40.0f), true).GetValueDegrees() == Approx(-40.0f));
	CHECK(GetSwimPitch(Degree(20.0f), true).GetValueDegrees() == Approx(20.0f));
}

TEST_CASE("The client goes on with the breath between two writes of the server", "[breath]")
{
	BreathPredictor predictor;
	CHECK_FALSE(predictor.ConsumeChange(1000));

	predictor.Anchor(30.0f, 30.0f, -1.0f, 1000);
	CHECK(predictor.GetCurrent(11'000) == Approx(20.0f));
	CHECK(predictor.GetCurrent(90'000) == 0.0f);

	CHECK(predictor.ConsumeChange(1000));
	CHECK_FALSE(predictor.ConsumeChange(1050));
	CHECK(predictor.ConsumeChange(1100));

	predictor.Anchor(20.0f, 30.0f, 3.0f, 11'000);
	CHECK(predictor.GetCurrent(12'000) == Approx(23.0f));
	CHECK(predictor.GetCurrent(20'000) == Approx(30.0f));
	CHECK(predictor.ConsumeChange(20'000));
	CHECK_FALSE(predictor.ConsumeChange(30'000));
}
