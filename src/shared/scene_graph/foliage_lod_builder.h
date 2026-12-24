// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <vector>

namespace mmo
{
	/// @brief A simplified piece of geometry whose vertices are taken from a source geometry.
	/// @details Only the positions may differ from the source, every other attribute (texture coordinates,
	///          normals, colours) is that of the source vertex, so the result works with the same material.
	struct FoliageLodGeometry
	{
		/// @brief For every vertex of the result the source vertex its attributes come from.
		std::vector<uint32> sourceVertices;

		/// @brief The positions, parallel to sourceVertices.
		std::vector<Vector3> positions;

		/// @brief Triangle list into the vertices above.
		std::vector<uint32> indices;
	};

	/// @brief Thins out geometry made of many small loose pieces, such as the leaf cards of a tree.
	/// @details Keeps an even share of the pieces, prefers the outer ones that form the silhouette, and enlarges
	///          the kept ones around their centre so that the crown stays as dense as before.
	/// @param positions The source positions.
	/// @param indices The source triangle list.
	/// @param keepShare The share of the pieces to keep, above 0 and up to 1.
	[[nodiscard]] FoliageLodGeometry ThinOutCards(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, float keepShare);

	/// @brief Reduces a connected surface such as a trunk with its branches by collapsing the edges that
	///        change its shape least. Loose twigs too small to matter are dropped first.
	/// @param positions The source positions.
	/// @param indices The source triangle list.
	/// @param keepShare The share of the triangles to aim for, above 0 and up to 1.
	[[nodiscard]] FoliageLodGeometry SimplifySurface(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, float keepShare);
}
