// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	class AABB;
	class Matrix4;
	struct Capsule;

	/// Checks whether a character's capsule reaches into the volume of a door. A door which closes
	/// on the local player must not block that player before it is left, or no way leads out of it.
	/// The capsule counts with the box around it in the door's own space, so the answer can only be
	/// too generous at the door's edges, never too strict.
	/// @param capsule The character's capsule in world space.
	/// @param doorBounds The bounds of the door's collision in the door's own space.
	/// @param doorTransform The door's world transform (rotation, translation and scale).
	/// @return true if the capsule reaches into the door. A door without bounds holds nobody.
	[[nodiscard]] bool IsCapsuleInsideDoor(const Capsule& capsule, const AABB& doorBounds, const Matrix4& doorTransform);
}
