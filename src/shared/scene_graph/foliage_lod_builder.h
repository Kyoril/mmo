// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector2.h"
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

	/// @brief Reduces the triangles of loose pieces with a cut-out texture, such as leaf cards, branches of a fir
	///        or palm fronds. Every piece stays, a bent one is only bent in fewer places.
	/// @param positions The source positions.
	/// @param texCoords The texture coordinates, parallel to the positions. What the texture shows moves no
	///        further than the tolerance either.
	/// @param indices The source triangle list.
	/// @param tolerance How far the surface may move, in units of the positions.
	[[nodiscard]] FoliageLodGeometry SimplifyCards(const std::vector<Vector3>& positions, const std::vector<Vector2>& texCoords, const std::vector<uint32>& indices, float tolerance);

	/// @brief Drops a share of the pieces of a dense crown and enlarges the others.
	/// @details Keeps pieces from everywhere in the crown. They grow just as much as it takes to cover as much
	///          of the picture as all of them did, and move inwards by their growth so the outline stays.
	///          Only for crowns of so many small pieces that no single one stands out.
	/// @param crown The pieces, for example the result of SimplifyCards.
	/// @param keepShare The share of the pieces to keep, above 0 and up to 1.
	[[nodiscard]] FoliageLodGeometry ThinOutCards(const FoliageLodGeometry& crown, float keepShare);

	/// @brief Reduces a connected surface such as a trunk with its branches by collapsing the edges that
	///        change its shape least. It keeps its thickness: where it is thin, it moves less than the tolerance
	///        allows.
	/// @param positions The source positions.
	/// @param indices The source triangle list.
	/// @param tolerance How far the surface may move, in units of the positions.
	/// @param twigThickness Loose twigs thinner than this are left out. The thickest piece always stays.
	[[nodiscard]] FoliageLodGeometry SimplifySurface(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, float tolerance, float twigThickness);

	/// @brief Counts the loose pieces of a geometry.
	[[nodiscard]] size_t CountPieces(const FoliageLodGeometry& geometry);

	/// @brief Estimates how much of the picture a crown covers, in square units, averaged over views from around it.
	/// @details Counts for every spot how many pieces lie behind each other there and takes each as half see-through,
	///          as the cut-out textures of leaves are.
	[[nodiscard]] float EstimateCoverage(const std::vector<Vector3>& positions, const std::vector<uint32>& indices);
}
