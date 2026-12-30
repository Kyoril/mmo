// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "mmo_edit/editors/world_editor/capture_camera.h"

using namespace mmo;

namespace
{
	const CaptureGroundHeight flat = [](float, float) { return std::optional(0.0f); };
	const CaptureFirstHit nothing = [](const Vector3&, const Vector3&) { return std::optional<float>(); };

	CaptureAim MakeAim(const float distance, const float yaw, const float pitch)
	{
		CaptureAim aim;
		aim.target = Vector3(10.0f, 1.0f, 20.0f);
		aim.distance = distance;
		aim.yawDegrees = yaw;
		aim.pitchDegrees = pitch;
		return aim;
	}

	/// Where the camera looks after `distance` metres.
	Vector3 LookingAt(const EditorViewpoint& view, const float distance)
	{
		return view.position + Quaternion(Degree(view.yawDegrees), Vector3::UnitY) * Quaternion(Degree(view.pitchDegrees), Vector3::UnitX) * Vector3::NegativeUnitZ * distance;
	}

	void CheckTargetInMiddle(const EditorViewpoint& view, const CaptureAim& aim)
	{
		CHECK((LookingAt(view, (aim.target - view.position).GetLength()) - aim.target).GetLength() < 0.05f);
	}
}

TEST_CASE("A free view is taken as ordered", "[capture_camera]")
{
	for (const float yaw : { 0.0f, 90.0f, 200.0f, 315.0f })
	{
		const CaptureAim aim = MakeAim(8.0f, yaw, -20.0f);
		const EditorViewpoint view = AimCamera(aim, flat, nothing);
		CHECK((view.position - aim.target).GetLength() == Approx(8.0f).margin(0.01));
		CHECK(view.yawDegrees == Approx(yaw).margin(0.1));
		CHECK(view.pitchDegrees == Approx(-20.0f).margin(0.1));
		CheckTargetInMiddle(view, aim);
	}

	// 0 looks north, so the camera stands south of the target.
	CHECK(AimCamera(MakeAim(8.0f, 0.0f, 0.0f), flat, nothing).position.z == Approx(28.0f).margin(0.01));
}

TEST_CASE("The camera never stands in the ground", "[capture_camera]")
{
	const CaptureAim aim = MakeAim(10.0f, 0.0f, 25.0f);
	const EditorViewpoint view = AimCamera(aim, flat, nothing);
	CHECK(view.position.y == Approx(0.5f).margin(0.01));
	CheckTargetInMiddle(view, aim);

	// Uphill of a target on a slope
	const CaptureGroundHeight slope = [](float, const float z) { return std::optional((z - 20.0f) * 0.5f); };
	const EditorViewpoint uphill = AimCamera(MakeAim(10.0f, 0.0f, 0.0f), slope, nothing);
	CHECK(uphill.position.y >= (uphill.position.z - 20.0f) * 0.5f);
	CheckTargetInMiddle(uphill, aim);
}

TEST_CASE("The camera moves in front of a hill between it and the target", "[capture_camera]")
{
	const CaptureGroundHeight hill = [](float, const float z) { return std::optional(z > 24.0f && z < 27.0f ? 6.0f : 0.0f); };
	const CaptureAim aim = MakeAim(10.0f, 0.0f, -5.0f);
	const EditorViewpoint view = AimCamera(aim, hill, nothing);
	CHECK(view.position.z < 24.1f);
	CHECK(view.position.z > 23.0f);
	CheckTargetInMiddle(view, aim);
}

TEST_CASE("The camera moves in front of a wall", "[capture_camera]")
{
	// A wall at z = 25, between the target and the ordered place
	const std::vector<Vector3> vertices{ { -50.0f, -50.0f, 25.0f }, { 50.0f, -50.0f, 25.0f }, { 0.0f, 80.0f, 25.0f } };
	const std::vector<uint32> indices{ 0, 1, 2 };
	const CaptureFirstHit wall = [&](const Vector3& from, const Vector3& to) { return FirstTriangleHit(vertices, indices, from, to); };

	const CaptureAim aim = MakeAim(10.0f, 0.0f, 0.0f);
	CHECK(AimCamera(aim, flat, wall).position.z == Approx(24.7f).margin(0.01));

	// Behind the camera and on the far side of the target it does not matter
	CHECK(AimCamera(MakeAim(4.0f, 0.0f, 0.0f), flat, wall).position.z == Approx(24.0f).margin(0.01));
	CHECK(AimCamera(MakeAim(10.0f, 180.0f, 0.0f), flat, wall).position.z == Approx(10.0f).margin(0.01));
}

TEST_CASE("The camera can look straight down and works without terrain", "[capture_camera]")
{
	const CaptureGroundHeight none = [](float, float) { return std::optional<float>(); };
	const EditorViewpoint view = AimCamera(MakeAim(10.0f, 45.0f, -90.0f), none, nothing);
	CHECK(view.position.y == Approx(11.0f).margin(0.01));
	CHECK(view.yawDegrees == Approx(45.0f));
	CHECK(view.pitchDegrees == Approx(-90.0f).margin(0.1));
}
