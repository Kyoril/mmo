// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "skinned_shadow_geometry.h"

#include "mesh.h"
#include "sub_mesh.h"
#include "base/macros.h"
#include "graphics/graphics_device.h"

#include <cstddef>

namespace mmo
{
	namespace
	{
		constexpr size_t WeightsPerVertex = 4;

		void DeclareVertex(VertexDeclaration& declaration)
		{
			using Vertex = SkinnedShadowGeometry::Vertex;
			static_assert(sizeof(Vertex) == 32);

			// The vertex shaders of materials ask for the full vertex. Nothing reads what they make of the rest
			// while only depth is written, so it aliases the position instead of taking up memory.
			declaration.AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Position);
			declaration.AddElement(0, 0, VertexElementType::ColorArgb, VertexElementSemantic::Diffuse);
			declaration.AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Normal);
			declaration.AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Binormal);
			declaration.AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Tangent);
			declaration.AddElement(0, 0, VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);
			declaration.AddElement(0, offsetof(Vertex, boneIndices), VertexElementType::UByte4, VertexElementSemantic::BlendIndices);
			declaration.AddElement(0, offsetof(Vertex, boneWeights), VertexElementType::Float4, VertexElementSemantic::BlendWeights);
		}
	}

	SkinnedShadowGeometry::SkinnedShadowGeometry(const Mesh& mesh, const std::vector<SkinnedPartSource>& sources)
	{
		size_t vertexCount = 0;
		size_t indexCount = 0;
		for (const SkinnedPartSource& source : sources)
		{
			vertexCount += source.positions.size();
			indexCount += source.indices.size();
		}

		std::vector<Vertex> vertices;
		vertices.reserve(vertexCount);
		m_indices.reserve(indexCount);
		for (const SkinnedPartSource& source : sources)
		{
			const SubMesh::VertexBoneAssignmentList& assignments = mesh.GetSubMesh(source.part).GetBoneAssignments();
			if (assignments.empty())
			{
				continue;
			}

			const size_t firstVertex = vertices.size();
			m_parts[source.part] = Range{ m_indices.size(), source.indices.size() };
			for (const uint32 index : source.indices)
			{
				m_indices.push_back(static_cast<uint32>(firstVertex) + index);
			}

			// Same rules as Mesh::CompileBoneAssignments: sorted by vertex, a vertex without a bone keeps its place
			auto assignment = assignments.begin();
			for (size_t v = 0; v < source.positions.size(); ++v)
			{
				Vertex& vertex = vertices.emplace_back(Vertex{ source.positions[v], {}, { 1.0f, 0.0f, 0.0f, 0.0f } });
				for (size_t i = 0; i < WeightsPerVertex && assignment != assignments.end() && assignment->first == v; ++i, ++assignment)
				{
					vertex.boneIndices[i] = static_cast<uint8>(assignment->second.boneIndex + 1);
					vertex.boneWeights[i] = assignment->second.weight;
				}
			}
		}

		DeclareVertex(*m_vertexData.vertexDeclaration);
		m_vertexData.vertexCount = static_cast<uint32>(vertices.size());
		if (!vertices.empty())
		{
			m_vertexData.vertexBufferBinding->SetBinding(0, GraphicsDevice::Get().CreateVertexBuffer(vertices.size(), sizeof(Vertex), BufferUsage::StaticWriteOnly, vertices.data()));
		}
	}

	bool SkinnedShadowGeometry::HasPart(const uint16 part) const
	{
		return m_parts.contains(part);
	}

	std::shared_ptr<IndexData> SkinnedShadowGeometry::GetIndices(const std::vector<uint16>& parts)
	{
		if (const auto it = m_combinations.find(parts); it != m_combinations.end())
		{
			if (std::shared_ptr<IndexData> known = it->second.lock())
			{
				return known;
			}
		}

		std::erase_if(m_combinations, [](const auto& combination) { return combination.second.expired(); });

		std::vector<uint32> indices;
		for (const uint16 part : parts)
		{
			const auto it = m_parts.find(part);
			ASSERT(it != m_parts.end());

			const auto first = m_indices.begin() + static_cast<ptrdiff_t>(it->second.first);
			indices.insert(indices.end(), first, first + static_cast<ptrdiff_t>(it->second.count));
		}

		auto data = std::make_shared<IndexData>();
		data->indexCount = indices.size();
		data->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(indices.size(), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, indices.data());
		m_combinations[parts] = data;
		return data;
	}
}
