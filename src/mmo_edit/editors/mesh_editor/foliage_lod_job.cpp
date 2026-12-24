// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_lod_job.h"

#include "mesh_collision_geometry.h"

#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"
#include "scene_graph/foliage_lod_builder.h"
#include "scene_graph/instanced_foliage.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/sub_mesh.h"

#include <array>
#include <cstring>

namespace mmo
{
	namespace
	{
		/// Shares of the leaf cards and of the surface triangles that a level keeps.
		struct LevelShares
		{
			float cards;
			float surface;
		};

		constexpr std::array<LevelShares, FoliageLodGroup::MaxLevels - 1> Levels = { { { 0.42f, 0.25f }, { 0.15f, 0.06f } } };

		/// Fills a submesh with vertices of another one, moved to the positions of the geometry.
		void FillSubMesh(SubMesh& target, const VertexData& source, const FoliageLodGeometry& geometry)
		{
			const VertexBufferPtr sourceBuffer = source.vertexBufferBinding->GetBuffer(0);
			const uint32 vertexSize = source.vertexDeclaration->GetVertexSize(0);
			const VertexElement* const positionElement = source.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Position);

			std::vector<uint8> vertices(geometry.positions.size() * vertexSize);
			const auto* const sourceVertices = static_cast<const uint8*>(sourceBuffer->Map(LockOptions::ReadOnly));
			for (size_t i = 0; i < geometry.positions.size(); ++i)
			{
				uint8* const vertex = vertices.data() + i * vertexSize;
				std::memcpy(vertex, sourceVertices + geometry.sourceVertices[i] * vertexSize, vertexSize);
				float* position = nullptr;
				positionElement->BaseVertexPointerToElement(vertex, &position);
				position[0] = geometry.positions[i].x;
				position[1] = geometry.positions[i].y;
				position[2] = geometry.positions[i].z;
			}
			sourceBuffer->Unmap();

			target.useSharedVertices = false;
			target.vertexData.reset(source.Clone(false));
			target.vertexData->vertexStart = 0;
			target.vertexData->vertexCount = static_cast<uint32>(geometry.positions.size());
			target.vertexData->vertexBufferBinding->SetBinding(0, GraphicsDevice::Get().CreateVertexBuffer(
				geometry.positions.size(), vertexSize, BufferUsage::StaticWriteOnly, vertices.data()));

			target.indexData = std::make_unique<IndexData>();
			target.indexData->indexStart = 0;
			target.indexData->indexCount = geometry.indices.size();
			if (geometry.positions.size() <= std::numeric_limits<uint16>::max())
			{
				const std::vector<uint16> shortIndices(geometry.indices.begin(), geometry.indices.end());
				target.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(shortIndices.size(), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, shortIndices.data());
			}
			else
			{
				target.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(geometry.indices.size(), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, geometry.indices.data());
			}
		}
	}

	bool BuildFoliageLodFiles(const String& assetPath)
	{
		const MeshPtr mesh = MeshManager::Get().Load(assetPath);
		if (!mesh || mesh->GetSubMeshCount() == 0)
		{
			ELOG("Foliage LODs: cannot load mesh " << assetPath);
			return false;
		}

		for (uint8 level = 1; level < FoliageLodGroup::MaxLevels; ++level)
		{
			const LevelShares& shares = Levels[level - 1];
			const String lodPath = InstancedFoliage::GetLodMeshName(assetPath, level);
			const auto lodMesh = std::make_shared<Mesh>(lodPath);
			size_t trianglesBefore = 0, trianglesAfter = 0;

			for (uint16 i = 0; i < mesh->GetSubMeshCount(); ++i)
			{
				SubMesh& source = mesh->GetSubMesh(i);
				const VertexData* const vertexData = source.useSharedVertices ? mesh->sharedVertexData.get() : source.vertexData.get();
				if (!vertexData || !source.indexData)
				{
					continue;
				}

				const RenderCollisionGeometry geometry = GatherRenderCollisionGeometry(*mesh, { i });
				const MaterialPtr& material = source.GetMaterial();
				const bool isCards = material && material->GetType() == MaterialType::Masked;
				const FoliageLodGeometry reduced = isCards
					? ThinOutCards(geometry.vertices, geometry.indices, shares.cards)
					: SimplifySurface(geometry.vertices, geometry.indices, shares.surface);
				trianglesBefore += geometry.indices.size() / 3;
				trianglesAfter += reduced.indices.size() / 3;
				if (reduced.indices.empty())
				{
					continue;
				}

				String name;
				mesh->GetSubMeshName(i, name);
				SubMesh& target = name.empty() ? lodMesh->CreateSubMesh() : lodMesh->CreateSubMesh(name);
				target.SetMaterial(material);
				target.SetVisibleByDefault(source.IsVisibleByDefault());
				FillSubMesh(target, *vertexData, reduced);
			}
			lodMesh->SetBounds(mesh->GetBounds());

			if (!SaveMeshWithRecipe(lodMesh, lodPath, nullptr))
			{
				return false;
			}
			ILOG("Foliage LODs: " << lodPath << " - " << trianglesAfter << " of " << trianglesBefore << " triangles");
		}
		return true;
	}
}
