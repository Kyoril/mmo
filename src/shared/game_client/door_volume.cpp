// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "door_volume.h"

#include "math/aabb.h"
#include "math/capsule.h"
#include "math/matrix4.h"

#include <algorithm>

namespace mmo
{
	bool IsCapsuleInsideDoor(const Capsule& capsule, const AABB& doorBounds, const Matrix4& doorTransform)
	{
		if (doorBounds.IsNull())
		{
			return false;
		}

		const Vector3 extents = (doorBounds.max - doorBounds.min) * 0.5f;
		const Vector3 localCenter = doorBounds.min + extents;
		const Vector3 center = doorTransform.TransformAffine(localCenter);

		const Vector3 localAxes[3] = {
			Vector3(extents.x, 0.0f, 0.0f),
			Vector3(0.0f, extents.y, 0.0f),
			Vector3(0.0f, 0.0f, extents.z)
		};

		for (const Vector3& localAxis : localAxes)
		{
			// Half the door's size along this axis in the world, scale included.
			Vector3 axis = doorTransform.TransformAffine(localCenter + localAxis) - center;
			const float halfSize = axis.GetLength();
			if (halfSize <= 0.0f)
			{
				continue;
			}

			axis /= halfSize;

			const float a = axis.Dot(capsule.GetPointA() - center);
			const float b = axis.Dot(capsule.GetPointB() - center);
			const float reach = halfSize + capsule.GetRadius();
			if (std::min(a, b) > reach || std::max(a, b) < -reach)
			{
				return false;
			}
		}

		return true;
	}
}
