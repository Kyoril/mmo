// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_lod_job.h"

#include "mesh_collision_geometry.h"

#include "assets/asset_registry.h"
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
		/// The size of a pixel at a distance of one unit, in the game's field of view on a screen of 1440 lines.
		constexpr float PixelSize = 0.0008f;

		/// What a level may change, in pixels at the distance from which on it is drawn.
		struct LevelRule
		{
			/// How far leaf cards may move. They change pixel by pixel, so more of a difference is fine.
			float cardTolerance;

			/// How far the surface of the trunk may move, which changes at once.
			float trunkTolerance;

			/// Share of the pieces a dense crown keeps.
			float keepShare;
		};

		constexpr std::array<LevelRule, FoliageLodGroup::MaxLevels - 1> Levels = { { { 1.5f, 1.0f, 1.0f }, { 2.0f, 1.5f, 0.5f }, { 2.0f, 2.0f, 0.3f } } };

		/// The last level is only for the far view. It is left out where it saves less than this share of the
		/// one before: another file and another draw call would gain nothing.
		constexpr float MinSavingOfLastLevel = 0.3f;

		/// Crowns of fewer pieces are never thinned out: these are fir branches or palm fronds, and every
		/// missing one is a hole in the tree.
		constexpr size_t MinPiecesToThinOut = 300;

		/// Twigs thinner than this many pixels are left out: early where a dense crown hides them, but where
		/// they can be seen only when nothing of them is left to see. Leaves would hang in the air otherwise.
		constexpr float TwigPixelsInDenseCrown = 1.0f;
		constexpr float TwigPixelsInTheOpen = 0.3f;

		bool HasLeafCards(SubMesh& subMesh)
		{
			const MaterialPtr& material = subMesh.GetMaterial();
			return material && material->GetType() == MaterialType::Masked;
		}

		/// Whether the plant has so many leaf cards that they hide its twigs.
		bool HasDenseCrown(Mesh& mesh)
		{
			for (uint16 i = 0; i < mesh.GetSubMeshCount(); ++i)
			{
				if (HasLeafCards(mesh.GetSubMesh(i)))
				{
					FoliageLodGeometry crown;
					RenderCollisionGeometry geometry = GatherRenderCollisionGeometry(mesh, { i });
					crown.positions = std::move(geometry.vertices);
					crown.indices = std::move(geometry.indices);
					if (CountPieces(crown) >= MinPiecesToThinOut)
					{
						return true;
					}
				}
			}
			return false;
		}

		std::vector<Vector2> ReadTexCoords(const VertexData& source)
		{
			const VertexBufferPtr buffer = source.vertexBufferBinding->GetBuffer(0);
			const uint32 vertexSize = source.vertexDeclaration->GetVertexSize(0);
			const VertexElement* const element = source.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::TextureCoordinate);

			std::vector<Vector2> texCoords(source.vertexCount);
			auto* vertex = static_cast<uint8*>(buffer->Map(LockOptions::ReadOnly)) + source.vertexStart * vertexSize;
			for (Vector2& texCoord : texCoords)
			{
				float* values = nullptr;
				element->BaseVertexPointerToElement(vertex, &values);
				texCoord = Vector2(values[0], values[1]);
				vertex += vertexSize;
			}
			buffer->Unmap();
			return texCoords;
		}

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

		const float twigPixels = HasDenseCrown(*mesh) ? TwigPixelsInDenseCrown : TwigPixelsInTheOpen;
		size_t trianglesOfPreviousLevel = 0;
		for (uint8 level = 1; level < FoliageLodGroup::MaxLevels; ++level)
		{
			const LevelRule& rule = Levels[level - 1];
			const float pixelSize = PixelSize * FoliageLodGroup::GetLevelDistance(level, mesh->GetBounds().GetExtents().GetLength());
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
				const bool isCards = HasLeafCards(source);
				FoliageLodGeometry reduced = isCards
					? SimplifyCards(geometry.vertices, ReadTexCoords(*vertexData), geometry.indices, rule.cardTolerance * pixelSize)
					: SimplifySurface(geometry.vertices, geometry.indices, rule.trunkTolerance * pixelSize, twigPixels * pixelSize);
				if (isCards && rule.keepShare < 1.0f && CountPieces(reduced) >= MinPiecesToThinOut)
				{
					reduced = ThinOutCards(reduced, rule.keepShare);
				}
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

			const bool isLast = level + 1 == FoliageLodGroup::MaxLevels;
			if (isLast && static_cast<float>(trianglesAfter) > static_cast<float>(trianglesOfPreviousLevel) * (1.0f - MinSavingOfLastLevel))
			{
				ILOG("Foliage LODs: " << lodPath << " left out - " << trianglesAfter << " triangles after " << trianglesOfPreviousLevel);
				if (AssetRegistry::HasFile(lodPath) && !AssetRegistry::RemoveFile(lodPath))
				{
					ELOG("Foliage LODs: cannot remove the outdated " << lodPath);
					return false;
				}
				break;
			}
			trianglesOfPreviousLevel = trianglesAfter;

			if (!SaveMeshWithRecipe(lodMesh, lodPath, nullptr))
			{
				return false;
			}
			ILOG("Foliage LODs: " << lodPath << " - " << trianglesAfter << " of " << trianglesBefore << " triangles, one pixel is " << pixelSize);
		}
		return true;
	}
}
