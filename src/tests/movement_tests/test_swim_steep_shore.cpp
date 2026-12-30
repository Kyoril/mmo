// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/triangle_collidable.h"
#include "test_helpers/simulate_movement.h"
#include "client_data/project.h"
#include "game/movement_ability.h"
#include "game/movement_type.h"
#include "math/capsule.h"

#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------------------
// A character swimming at the surface is held below it. On a shore too steep to stand on, that must not
// press the character into the ground, where it could not move in any direction any more.
// ---------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		constexpr float frame = 1.0f / 60.0f;

		std::shared_ptr<TestGameUnit> CreateSwimmer(TestScene& scene, TestNetClient& net, const proto_client::Project& project, const Vector3& position)
		{
			auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetReportsAsPlayerForTest(true);
			unit->SetSpeed(movement_type::Run, 7.0f);
			unit->SetSpeed(movement_type::Backwards, 4.5f);
			unit->SetSpeed(movement_type::Swim, 4.75f);
			unit->SetSpeed(movement_type::SwimBackwards, 2.5f);
			unit->SetColliderForTest(Capsule(Vector3(0.0f, 0.35f, 0.0f), Vector3(0.0f, 1.65f, 0.0f), 0.35f));
			scene.GetRootSceneNode().AddChild(*unit->GetSceneNode());
			unit->GetSceneNode()->SetPosition(position);
			unit->GetUnitMovement()->SetMovementMode(MovementMode::Falling);
			return unit;
		}
	}

	TEST_CASE("A swimmer who pushes against a notch in a steep shore can swim away again", "[swim_steep_shore]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;
		net.SetWaterSurface(0.0f);

		// Two steep banks meet in a gully that rises out of the water towards +X.
		const float rise = GENERATE(0.7f, 1.0f, 1.4f);
		const float bank = GENERATE(1.2f, 1.8f);
		TriangleCollidable shore;
		const Vector3 low(-10.0f, -10.0f * rise, 0.0f);
		const Vector3 high(10.0f, 10.0f * rise, 0.0f);
		const Vector3 side(0.0f, 10.0f * bank, 10.0f);
		const Vector3 otherSide(0.0f, 10.0f * bank, -10.0f);
		shore.AddTriangle(low, low + side, high + side);
		shore.AddTriangle(low, high + side, high);
		shore.AddTriangle(low, high, high + otherSide);
		shore.AddTriangle(low, high + otherSide, low + otherSide);
		scene.SetCollidables({ &shore });

		const auto unit = CreateSwimmer(scene, net, project, Vector3(-5.0f, -1.5f, 0.0f));

		float highest = -100.0f;
		SimulateMovement(*unit, Vector3::UnitX, 180, frame, [&highest](int step, const Vector3& position, const Vector3&)
			{
				if (step > 30)
				{
					highest = std::max(highest, position.y);
				}
			});
		const Vector3 inNotch = unit->GetPosition();
		CAPTURE(rise, bank, inNotch.x, inNotch.y, inNotch.z, highest);

		// The shore is too steep to walk on, and swimming against it is no way up either.
		CHECK(highest < -swim::SurfaceMargin + 0.35f);

		SimulateMovement(*unit, -Vector3::UnitX, 60, frame);
		CHECK(unit->GetPosition().x < inNotch.x - 1.0f);
	}

	TEST_CASE("A swimmer reaches the swim speed it was given", "[swim_speed]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;
		net.SetWaterSurface(0.0f);

		const float speed = GENERATE(2.0f, 4.75f, 12.0f, 30.0f);
		const auto unit = CreateSwimmer(scene, net, project, Vector3(0.0f, -5.0f, 0.0f));
		unit->SetSpeed(movement_type::Swim, speed);

		SimulateMovement(*unit, Vector3::UnitX, 120, frame);
		const float before = unit->GetPosition().x;
		SimulateMovement(*unit, Vector3::UnitX, 60, frame);
		CHECK(unit->GetPosition().x - before == Approx(speed).epsilon(0.03));
	}
}
