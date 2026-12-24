// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "graphics/vertex_index_data.h"
#include "math/vector3.h"

#include <map>
#include <memory>
#include <vector>

namespace mmo
{
	class Mesh;

	/// @brief Positions and triangles of one part of a skinned mesh, as read from its file.
	struct SkinnedPartSource
	{
		/// @brief Index of the sub mesh.
		uint16 part { 0 };

		/// @brief Position of every vertex in mesh space.
		std::vector<Vector3> positions;

		/// @brief Three indices into positions per triangle.
		std::vector<uint32> indices;
	};

	/// @brief The parts of a skinned mesh in one vertex buffer, so that a figure can be drawn into a shadow
	///        map in a single call instead of one per part.
	/// @details A shadow map only needs to know where the vertices are. The buffer holds the positions and bone
	///          weights of all parts, and every combination of parts that figures wear gets an index buffer.
	///          Figures dressed alike share it, and it goes when the last of them does.
	///
	///          Main thread only.
	class SkinnedShadowGeometry final : public NonCopyable
	{
	public:
		/// @brief One vertex of the shared buffer.
		struct Vertex
		{
			Vector3 position;

			/// Bone index plus one, 0 = no bone. What the skinned vertex shader expects.
			uint8 boneIndices[4];

			float boneWeights[4];
		};

		/// @brief Copies the parts of a mesh whose bone weights have been compiled.
		/// @param mesh The mesh, which provides the bone weights.
		/// @param sources The parts. Those without bone weights are left out: they are not drawn skinned.
		SkinnedShadowGeometry(const Mesh& mesh, const std::vector<SkinnedPartSource>& sources);

	public:
		/// @brief Whether a part can be drawn from the shared buffer.
		[[nodiscard]] bool HasPart(uint16 part) const;

		/// @brief Gets the shared vertices.
		/// @remark Every element a vertex shader may ask for is declared, but only the position and the bones
		///         hold their own data. Whatever else a shader derives is meaningless.
		[[nodiscard]] VertexData& GetVertexData() { return m_vertexData; }

		/// @brief Gets the triangles of a combination of parts.
		/// @param parts Indices of the sub meshes, ascending. HasPart must be true for each of them.
		/// @return The indices, shared by everyone who asks for the same combination and freed with the last
		///         reference.
		[[nodiscard]] std::shared_ptr<IndexData> GetIndices(const std::vector<uint16>& parts);

	private:
		/// Where the triangles of a part lie in m_indices.
		struct Range
		{
			size_t first;
			size_t count;
		};

		std::map<uint16, Range> m_parts;
		std::vector<uint32> m_indices;
		VertexData m_vertexData;
		std::map<std::vector<uint16>, std::weak_ptr<IndexData>> m_combinations;
	};
}
