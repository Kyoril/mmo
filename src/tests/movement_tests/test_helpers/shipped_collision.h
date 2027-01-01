// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "triangle_collidable.h"

#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/matrix4.h"

#include <initializer_list>

namespace mmo
{
	/// @brief Adds the collision triangles of a mesh from data/client to a collidable, in mesh space by default.
	/// @param path Mesh file relative to data/client.
	/// @param region Only triangles that touch this box are added (the collidable tests every triangle).
	/// @param target Receives the triangles.
	/// @param transform Where the mesh stands. The region and the added triangles are in the space this leads to.
	/// @return False if the file is missing (data/client not checked out) or has no collision.
	bool AddShippedCollision(const String& path, const AABB& region, TriangleCollidable& target, const Matrix4& transform = Matrix4::Identity);
}
