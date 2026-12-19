// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "frame_ui/stage_projection.h"

using namespace mmo;

namespace
{
	constexpr float FovY = 0.785398f;
	constexpr StagePoint Center{ 1270.0f, 540.0f };
	constexpr StageCamera Reference{ 5.0f, 1.0f };
	constexpr float WallY = 625.0f;

	StageProjection MakeStage()
	{
		return StageProjection(Center, StageProjection::GetFocalLength(1000.0f, FovY), Reference, WallY);
	}
}

TEST_CASE("The painting is undistorted from the reference camera", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	for (const StagePoint point : { StagePoint{ 100.0f, 20.0f }, StagePoint{ 1270.0f, 540.0f }, StagePoint{ 1800.0f, 625.0f }, StagePoint{ 700.0f, 1080.0f } })
	{
		const StagePoint result = stage.Reproject(point, Reference);
		CHECK(result.x == Approx(point.x));
		CHECK(result.y == Approx(point.y));
	}
}

TEST_CASE("The painted ground under the feet follows them through every camera", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	const StagePoint feet = stage.ProjectGround(0.0f, 0.0f, Reference);
	const StagePoint beside = stage.ProjectGround(0.4f, -0.3f, Reference);

	for (const StageCamera camera : { StageCamera{ 2.25f, 1.35f }, StageCamera{ 3.5f, 1.2f }, StageCamera{ 2.25f, 1.62f }, StageCamera{ 5.0f, 1.0f } })
	{
		const StagePoint paintedFeet = stage.Reproject(feet, camera);
		const StagePoint modelFeet = stage.ProjectGround(0.0f, 0.0f, camera);
		CHECK(paintedFeet.x == Approx(modelFeet.x));
		CHECK(paintedFeet.y == Approx(modelFeet.y));

		const StagePoint paintedBeside = stage.Reproject(beside, camera);
		const StagePoint modelBeside = stage.ProjectGround(0.4f, -0.3f, camera);
		CHECK(paintedBeside.x == Approx(modelBeside.x));
		CHECK(paintedBeside.y == Approx(modelBeside.y));
	}
}

TEST_CASE("The wall grows less than the model when the camera moves in", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	const StageCamera closeUp{ 2.25f, 1.35f };

	const float wallScale = (stage.Reproject({ 1470.0f, 300.0f }, closeUp).x - Center.x) / 200.0f;
	const float modelScale = Reference.distance / closeUp.distance;
	CHECK(wallScale > 1.05f);
	CHECK(wallScale < 1.5f);
	CHECK(modelScale > 2.0f);
}

TEST_CASE("Ground and wall stay joined", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	const StageCamera closeUp{ 2.25f, 1.35f };
	const StagePoint wall = stage.Reproject({ 700.0f, WallY }, closeUp);
	const StagePoint ground = stage.Reproject({ 700.0f, WallY + 0.001f }, closeUp);
	CHECK(wall.x == Approx(ground.x).margin(0.1f));
	CHECK(wall.y == Approx(ground.y).margin(0.1f));
}

TEST_CASE("Ground behind the camera stays below the view", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	const StagePoint point = stage.Reproject({ 1270.0f, 1300.0f }, { 1.0f, 1.35f });
	CHECK(point.y > 1080.0f);
}

TEST_CASE("A swaying camera leaves the feet in place and shifts what is behind and before them", "[stage_projection]")
{
	const StageProjection stage = MakeStage();
	const StageCamera swayed{ 5.0f, 1.0f, 0.2f, 0.1f };

	const StagePoint feet = stage.ProjectGround(0.0f, 0.0f, Reference);
	const StagePoint swayedFeet = stage.ProjectGround(0.0f, 0.0f, swayed);
	CHECK(swayedFeet.x == Approx(feet.x));
	CHECK(swayedFeet.y == Approx(feet.y));

	// A step to the right: the wall follows the camera, the ground before the feet goes the other way.
	CHECK(stage.Reproject({ 1270.0f, 300.0f }, swayed).x > 1270.0f + 1.0f);
	CHECK(stage.Reproject({ 1270.0f, 1080.0f }, swayed).x < 1270.0f - 1.0f);

	// A step up: the wall rises, the ground before the feet sinks.
	CHECK(stage.Reproject({ 1270.0f, 300.0f }, swayed).y < 300.0f - 1.0f);
	CHECK(stage.Reproject({ 1270.0f, 1080.0f }, swayed).y > 1080.0f + 1.0f);
}
