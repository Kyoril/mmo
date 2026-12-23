// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/door_volume.h"

#include "math/aabb.h"
#include "math/capsule.h"
#include "math/degree.h"
#include "math/matrix4.h"
#include "math/quaternion.h"

using namespace mmo;

namespace
{
	/// A closed door of two leaves: 4 m wide, 5 m high, 0.6 m thick.
	const AABB s_door(Vector3(-2.0f, 0.0f, -0.3f), Vector3(2.0f, 5.0f, 0.3f));

	/// The capsule of a character standing at a position, like UnitMovement builds it.
	Capsule CharacterAt(const Vector3& feet)
	{
		constexpr float radius = 0.35f;
		return Capsule(feet + Vector3(0.0f, radius, 0.0f), feet + Vector3(0.0f, radius + 1.3f, 0.0f), radius);
	}

	Matrix4 DoorAt(const Vector3& position, const float degrees, const float scale = 1.0f)
	{
		Matrix4 transform;
		transform.MakeTransform(position, Vector3(scale, scale, scale), Quaternion(Degree(degrees), Vector3::UnitY));
		return transform;
	}
}

TEST_CASE("A character in the doorway is inside the closing door, one beside it is not", "[door_volume]")
{
	const Matrix4 door = DoorAt(Vector3(-6.0f, 1.0f, 6.0f), 0.0f);

	CHECK(IsCapsuleInsideDoor(CharacterAt(Vector3(-6.0f, 1.0f, 6.0f)), s_door, door));

	// The capsule still reaches into the door until its radius has cleared it as well.
	CHECK(IsCapsuleInsideDoor(CharacterAt(Vector3(-6.0f, 1.0f, 6.6f)), s_door, door));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(-6.0f, 1.0f, 6.7f)), s_door, door));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(-6.0f, 1.0f, 5.3f)), s_door, door));

	// Past the side of the door, and on the floor above it.
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(-3.6f, 1.0f, 6.0f)), s_door, door));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(-6.0f, 6.1f, 6.0f)), s_door, door));
}

TEST_CASE("The volume of a door turns with it", "[door_volume]")
{
	// At a quarter turn the door runs along Z.
	const Matrix4 quarter = DoorAt(Vector3::Zero, 90.0f);
	CHECK(IsCapsuleInsideDoor(CharacterAt(Vector3(0.0f, 0.0f, 1.8f)), s_door, quarter));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(1.8f, 0.0f, 0.0f)), s_door, quarter));

	// A door across the corner must not hold somebody who stands well in front of it, where the
	// box around the turned door would still reach.
	const Matrix4 diagonal = DoorAt(Vector3::Zero, 45.0f);
	const Quaternion turn(Degree(45.0f), Vector3::UnitY);
	CHECK(IsCapsuleInsideDoor(CharacterAt(turn * Vector3(1.5f, 0.0f, 0.0f)), s_door, diagonal));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(turn * Vector3(0.0f, 0.0f, 0.8f)), s_door, diagonal));
}

TEST_CASE("The volume of a door grows with its scale, the character does not", "[door_volume]")
{
	const Matrix4 door = DoorAt(Vector3::Zero, 0.0f, 2.0f);
	CHECK(IsCapsuleInsideDoor(CharacterAt(Vector3(0.0f, 0.0f, 0.9f)), s_door, door));
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3(0.0f, 0.0f, 1.0f)), s_door, door));
}

TEST_CASE("A door without collision holds nobody", "[door_volume]")
{
	CHECK_FALSE(IsCapsuleInsideDoor(CharacterAt(Vector3::Zero), AABB(), DoorAt(Vector3::Zero, 0.0f)));
}
