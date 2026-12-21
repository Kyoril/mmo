// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/matrix4.h"
#include "math/vector3.h"

namespace mmo::volumetric_fog
{
	/// @brief Builds the matrix the fog shaders turn screen positions into world-space rays with: the inverse of the
	///        view-projection without the camera's translation.
	/// @details The translation must stay out. Unprojecting a far plane point through the full inverse and subtracting
	///          the camera position again cancels almost all float digits when the near plane is close (0.01 m): the
	///          rays were off by up to 0.004 rad, differently for every camera position, and the fog shook by several
	///          pixels while walking.
	/// @param projection The camera's perspective projection matrix.
	/// @param view The camera's view matrix.
	[[nodiscard]] inline Matrix4 MakeFogRayMatrix(const Matrix4& projection, Matrix4 view)
	{
		view[0][3] = 0.0f;
		view[1][3] = 0.0f;
		view[2][3] = 0.0f;
		return (projection * view).Inverse();
	}

	/// @brief World-space unit ray through a screen position in normalized device coordinates (y up).
	/// @param rayMatrix The matrix from MakeFogRayMatrix.
	/// @remark Mirrored by FogWorldRay in VolumetricFogCommon.hlsli.
	[[nodiscard]] inline Vector3 FogWorldRay(const Matrix4& rayMatrix, const float ndcX, const float ndcY)
	{
		// The homogeneous w only scales the point along the ray, so it is not needed (and it is the one component
		// that still suffers from cancellation).
		const Vector3 ray(
			rayMatrix[0][0] * ndcX + rayMatrix[0][1] * ndcY + rayMatrix[0][2] + rayMatrix[0][3],
			rayMatrix[1][0] * ndcX + rayMatrix[1][1] * ndcY + rayMatrix[1][2] + rayMatrix[1][3],
			rayMatrix[2][0] * ndcX + rayMatrix[2][1] * ndcY + rayMatrix[2][2] + rayMatrix[2][3]);
		return ray.NormalizedCopy();
	}
}
