// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "triangle_collidable.h"

#include "base/typedefs.h"
#include "math/aabb.h"

#include <initializer_list>

namespace mmo
{
	/// @brief Adds the collision triangles of a mesh from data/client to a collidable, in mesh space.
	/// @param path Mesh file relative to data/client.
	/// @param region Only triangles that touch this box are added (the collidable tests every triangle).
	/// @param target Receives the triangles.
	/// @return False if the file is missing (data/client not checked out) or has no collision.
	bool AddShippedCollision(const String& path, const AABB& region, TriangleCollidable& target);
}
