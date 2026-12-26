// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_chunk.h"
#include "foliage.h"
#include "foliage_lod_group.h"
#include "camera.h"
#include "render_queue.h"
#include "render_operation.h"
#include "sub_mesh.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"

#include <cmath>

namespace mmo
{
	String FoliageChunk::s_movableType = "FoliageChunk";
	String FoliageChunk::s_instancedMovableType = "InstancedFoliageChunk";
	bool FoliageChunk::s_perInstanceCulling = true;

	FoliageChunk::FoliageChunk(
		Foliage& parent,
		const FoliageLayerPtr& layer,
		const int32 chunkX,
		const int32 chunkZ,
		const float chunkSize)
		: FoliageChunk(layer, chunkX, chunkZ, chunkSize)
	{
		m_parent = &parent;
	}

	FoliageChunk::FoliageChunk(
		const FoliageLayerPtr& layer,
		const int32 chunkX,
		const int32 chunkZ,
		const float chunkSize)
		: m_parent(nullptr)
		, m_layer(layer)
		, m_chunkX(chunkX)
		, m_chunkZ(chunkZ)
		, m_chunkSize(chunkSize)
	{
		// Calculate initial bounds
		const float halfSize = chunkSize * 0.5f;
		const float centerX = static_cast<float>(chunkX) * chunkSize + halfSize;
		const float centerZ = static_cast<float>(chunkZ) * chunkSize + halfSize;

		// Initial bounds - will be updated when instances are added
		m_bounds = AABB(
			Vector3(centerX - halfSize, -1000.0f, centerZ - halfSize),
			Vector3(centerX + halfSize, 1000.0f, centerZ + halfSize)
		);

		// Looked up once: this is asked for every draw
		const MaterialPtr material = FoliageChunk::GetMaterial();
		SetCastShadows(layer->GetSettings().castShadows && (!material || material->IsCastingShadows()));
	}

	Vector3 FoliageChunk::GetChunkCenter() const
	{
		const float halfSize = m_chunkSize * 0.5f;
		return Vector3(
			static_cast<float>(m_chunkX) * m_chunkSize + halfSize,
			m_bounds.GetCenter().y,
			static_cast<float>(m_chunkZ) * m_chunkSize + halfSize
		);
	}

	void FoliageChunk::ClearInstances()
	{
		m_instances.clear();
		m_instanceSpheres.clear();
		m_needsRebuild = true;
	}

	void FoliageChunk::AddInstance(const FoliageInstanceData& instanceData)
	{
		m_instances.push_back(instanceData);
		m_needsRebuild = true;
	}

	void FoliageChunk::SetLodGroup(std::shared_ptr<const FoliageLodGroup> group, const uint8 level)
	{
		m_lodGroup = std::move(group);
		m_lodLevel = level;
	}

	void FoliageChunk::BuildBuffers(GraphicsDevice& device)
	{
		if (m_instances.empty())
		{
			m_instanceBuffer = nullptr;
			m_vertexData = nullptr;
			m_indexData = nullptr;
			m_needsRebuild = false;
			return;
		}

		// Get the mesh from the layer
		const auto& mesh = m_layer->GetMesh();
		const uint16 submeshIndex = m_layer->GetSubmeshIndex();
		if (!mesh || mesh->GetSubMeshCount() <= submeshIndex)
		{
			m_needsRebuild = false;
			return;
		}

		// Clone vertex and index data from the layer's submesh
		const auto& subMesh = mesh->GetSubMesh(submeshIndex);

		// Clone vertex data
		if (subMesh.useSharedVertices && mesh->sharedVertexData)
		{
			m_vertexData.reset(mesh->sharedVertexData->Clone(false, &device));
		}
		else if (subMesh.vertexData)
		{
			m_vertexData.reset(subMesh.vertexData->Clone(false, &device));
		}

		// Clone index data
		if (subMesh.indexData)
		{
			m_indexData.reset(subMesh.indexData->Clone(false));
		}

		// Create instance buffer with transform matrices
		const size_t bufferSize = m_instances.size() * sizeof(FoliageInstanceData);
		m_instanceBuffer = device.CreateVertexBuffer(
			m_instances.size(),
			sizeof(FoliageInstanceData),
			BufferUsage::Dynamic,
			m_instances.data()
		);

		// Create constant buffer for instance count and other per-chunk data
		struct ChunkConstants
		{
			uint32 instanceCount;
			float padding[3];
		};

		ChunkConstants constants;
		constants.instanceCount = static_cast<uint32>(m_instances.size());
		constants.padding[0] = constants.padding[1] = constants.padding[2] = 0.0f;

		m_instanceConstantBuffer = device.CreateConstantBuffer(sizeof(ChunkConstants), &constants);

		// Per-instance bounding spheres for culling: the mesh bounds' centre moved into world space,
		// with a radius scaled by the largest axis scale so non-uniformly scaled instances are covered.
		m_device = &device;
		m_culledInstanceBuffer.reset();
		m_drawCulled = false;
		m_drawInstanceCount = static_cast<uint32>(m_instances.size());
		m_instanceSpheres.clear();
		m_instanceSpheres.reserve(m_instances.size());
		m_largestInstanceExtent = 0.0f;
		{
			const AABB& meshBounds = mesh->GetBounds();
			const Vector3 localCenter = meshBounds.GetCenter();
			const Vector3 localExtents = meshBounds.GetExtents();
			const float localRadius = localExtents.GetLength();
			const float localExtent = std::max(localExtents.x, std::max(localExtents.y, localExtents.z));

			for (const auto& instance : m_instances)
			{
				const Matrix4& m = instance.worldMatrix;
				const float scaleX = Vector3(m[0][0], m[1][0], m[2][0]).GetLength();
				const float scaleY = Vector3(m[0][1], m[1][1], m[2][1]).GetLength();
				const float scaleZ = Vector3(m[0][2], m[1][2], m[2][2]).GetLength();
				const float maxScale = std::max(scaleX, std::max(scaleY, scaleZ));

				const Vector3 center = m.TransformAffine(localCenter);
				m_instanceSpheres.emplace_back(center.x, center.y, center.z, localRadius * maxScale);
				m_largestInstanceExtent = std::max(m_largestInstanceExtent, localExtent * maxScale);
			}
		}

		// Update bounds based on instances
		UpdateBounds();

		m_needsRebuild = false;
	}

	void FoliageChunk::UpdateBounds()
	{
		if (m_instances.empty())
		{
			return;
		}

		// Get mesh bounds
		const auto& mesh = m_layer->GetMesh();
		if (!mesh)
		{
			return;
		}

		const AABB& meshBounds = mesh->GetBounds();
		
		// Initialize with first instance bounds
		Vector3 minBounds(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
		Vector3 maxBounds(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());

		for (const auto& instance : m_instances)
		{
			// Transform mesh bounds by instance matrix
			const auto& worldMatrix = instance.worldMatrix;
			
			// Get the 8 corners of the mesh bounding box and transform them
			Vector3 corners[8];
			meshBounds.GetCorners(corners);

			for (const auto& corner : corners)
			{
				const Vector3 transformedCorner = worldMatrix.TransformAffine(corner);
				minBounds.x = std::min(minBounds.x, transformedCorner.x);
				minBounds.y = std::min(minBounds.y, transformedCorner.y);
				minBounds.z = std::min(minBounds.z, transformedCorner.z);
				maxBounds.x = std::max(maxBounds.x, transformedCorner.x);
				maxBounds.y = std::max(maxBounds.y, transformedCorner.y);
				maxBounds.z = std::max(maxBounds.z, transformedCorner.z);
			}
		}

		m_bounds = AABB(minBounds, maxBounds);
		m_boundingRadius = (maxBounds - minBounds).GetLength() * 0.5f;
	}

	const String& FoliageChunk::GetMovableType() const
	{
		// Procedural ground cover (grass) belongs to a Foliage parent, authored instanced meshes
		// (trees) do not. Distinct names let diagnostics tell the two apart.
		return m_parent ? s_movableType : s_instancedMovableType;
	}

	const AABB& FoliageChunk::GetBoundingBox() const
	{
		return m_bounds;
	}

	float FoliageChunk::GetBoundingRadius() const
	{
		return m_boundingRadius;
	}

	void FoliageChunk::VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables)
	{
		if (HasInstances() && m_instanceBuffer)
		{
			visitor.Visit(*this, 0, false);
		}
	}

	void FoliageChunk::PopulateRenderQueue(RenderQueue& queue)
	{
		// Consumed here: every pass sets its camera right before populating, and a camera pointer kept
		// past this point could outlive the camera.
		Camera* const cullCamera = m_cullCamera;
		m_cullCamera = nullptr;

		if (!HasInstances() || !m_instanceBuffer || !m_vertexData || !m_indexData)
		{
			return;
		}

		m_drawCulled = false;
		m_drawFading = false;
		m_culledUploadPending = false;
		m_drawInstanceCount = static_cast<uint32>(m_instances.size());

		// Of the chunks that hold the same instances in different detail, each draws its own share
		const std::vector<uint32>* candidates = nullptr;
		if (m_lodGroup)
		{
			if (cullCamera && cullCamera->UsesCoarsestDetail())
			{
				if (!m_lodGroup->IsCoarsest(m_lodLevel))
				{
					return;
				}
			}
			else if (!m_lodGroup->HoldsAll(m_lodLevel))
			{
				candidates = &m_lodGroup->GetInstances(m_lodLevel);
				if (candidates->empty())
				{
					return;
				}

				m_visibleScratch = *candidates;
				m_drawFading = m_lodGroup->IsFading() && DrawsInPart();
				if (m_lodGroup->IsFading() && !m_drawFading)
				{
					DropHalfFadedInstances();
					if (m_visibleScratch.empty())
					{
						return;
					}
					m_lodScratch = m_visibleScratch;
					candidates = &m_lodScratch;
				}
				m_drawCulled = true;
				m_culledUploadPending = true;
				m_drawInstanceCount = static_cast<uint32>(m_visibleScratch.size());
			}
		}

		// The chunk as a whole passed the frustum test, but a chunk spans a large cell: only a few of
		// its instances may be inside the frustum, especially for the tight near shadow cascades.
		// Upload just those, so the GPU does not transform (and rasterize) the rest.
		if (s_perInstanceCulling && cullCamera && m_device && m_instanceSpheres.size() == m_instances.size())
		{
			Plane planes[6];
			cullCamera->ExtractFrustumPlanes(planes);
			const bool infiniteFar = cullCamera->GetFarClipDistance() == 0.0f;

			// A chunk entirely inside the frustum keeps every instance: skip the per-instance tests.
			const AABB& bounds = GetWorldBoundingBox(true);
			const Vector3 boundsCenter = bounds.GetCenter();
			const Vector3 boundsHalfSize = bounds.GetExtents();
			// Only planes which cut through the chunk can reject an instance: the whole chunk is on the
			// inner side of the others.
			Plane cuttingPlanes[6];
			int cuttingPlaneCount = 0;
			for (int plane = 0; plane < 6; ++plane)
			{
				if (plane == FrustumPlaneFar && infiniteFar)
				{
					continue;
				}

				const Vector3& normal = planes[plane].normal;
				const float projectedRadius = std::abs(normal.x) * boundsHalfSize.x + std::abs(normal.y) * boundsHalfSize.y + std::abs(normal.z) * boundsHalfSize.z;
				if (planes[plane].GetDistance(boundsCenter) < projectedRadius)
				{
					cuttingPlanes[cuttingPlaneCount++] = planes[plane];
				}
			}

			if (cuttingPlaneCount > 0)
			{
				// Written with plain pointers and arithmetic: this runs for every instance of every cut
				// chunk in every pass, where the call overhead of the math types dominates a Debug build.
				const uint32 instanceCount = static_cast<uint32>(candidates ? candidates->size() : m_instances.size());
				const uint32* const candidateIndices = candidates ? candidates->data() : nullptr;
				m_visibleScratch.resize(instanceCount);
				uint32* const visibleIndices = m_visibleScratch.data();
				const Vector4* const spheres = m_instanceSpheres.data();
				uint32 visibleCount = 0;
				for (uint32 i = 0; i < instanceCount; ++i)
				{
					const uint32 index = candidateIndices ? candidateIndices[i] : i;
					const Vector4& sphere = spheres[index];

					bool visible = true;
					for (int plane = 0; plane < cuttingPlaneCount; ++plane)
					{
						const Plane& p = cuttingPlanes[plane];
						if (p.normal.x * sphere.x + p.normal.y * sphere.y + p.normal.z * sphere.z + p.d < -sphere.w)
						{
							visible = false;
							break;
						}
					}

					if (visible)
					{
						visibleIndices[visibleCount++] = index;
					}
				}
				m_visibleScratch.resize(visibleCount);

				if (m_visibleScratch.empty())
				{
					return;
				}

				if (m_visibleScratch.size() < m_instances.size())
				{
					m_drawCulled = true;
					m_culledUploadPending = true;
					m_drawInstanceCount = static_cast<uint32>(m_visibleScratch.size());
				}
			}
		}

		// Translucent materials (waterfalls, glass) go to the forward transparent group like an entity's
		// translucent submeshes: in Main they would be written into the GBuffer as if opaque.
		uint8 renderQueueGroup = Main;
		if (const MaterialPtr material = GetMaterial(); material && material->IsTranslucent())
		{
			renderQueueGroup += 10;
		}

		queue.AddRenderable(*this, renderQueueGroup);
	}

	void FoliageChunk::SetCurrentCamera(Camera& cam)
	{
		MovableObject::SetCurrentCamera(cam);
		m_cullCamera = &cam;
	}

	void FoliageChunk::UploadCulledInstances()
	{
		if (!m_culledUploadPending)
		{
			return;
		}
		m_culledUploadPending = false;

		if (!m_culledInstanceBuffer)
		{
			m_culledInstanceBuffer = m_device->CreateVertexBuffer(m_instances.size(), sizeof(FoliageInstanceData), BufferUsage::DynamicWriteOnlyDiscardable, nullptr);
		}

		// Discard renames the buffer, so a draw of an earlier pass that still reads the previous
		// contents is unaffected.
		auto* memory = m_culledInstanceBuffer ? static_cast<FoliageInstanceData*>(m_culledInstanceBuffer->Map(LockOptions::Discard)) : nullptr;
		if (!memory)
		{
			// Fall back to drawing the whole chunk
			m_drawCulled = false;
			m_drawInstanceCount = static_cast<uint32>(m_instances.size());
			return;
		}

		WriteVisibleInstances(memory);
		m_culledInstanceBuffer->Unmap();
	}

	void FoliageChunk::WriteVisibleInstances(MeshInstanceData* target) const
	{
		for (const uint32 index : m_visibleScratch)
		{
			*target = m_instances[index];
			if (m_drawFading)
			{
				if (const float coverage = m_lodGroup->GetCoverage(m_lodLevel, index); coverage < 1.0f)
				{
					target->color.w = instance_coverage::Pack(coverage);
				}
			}
			++target;
		}
	}

	bool FoliageChunk::DrawsInPart() const
	{
		const MaterialPtr material = GetMaterial();
		return material && material->GetType() == MaterialType::Masked;
	}

	void FoliageChunk::DropHalfFadedInstances()
	{
		std::erase_if(m_visibleScratch, [this](const uint32 index)
		{
			const float coverage = m_lodGroup->GetCoverage(m_lodLevel, index);
			return coverage >= 0.0f ? coverage < 0.5f : coverage >= -0.5f;
		});
	}

	const void* FoliageChunk::GetInstancingGeometry() const
	{
		if (m_parent || !m_layer)
		{
			return nullptr;
		}

		const MeshPtr& mesh = m_layer->GetMesh();
		const uint16 submeshIndex = m_layer->GetSubmeshIndex();
		if (!mesh || mesh->GetSubMeshCount() <= submeshIndex)
		{
			return nullptr;
		}

		const MaterialPtr material = GetMaterial();
		if (!material || material->IsTranslucent() || material->SamplesSceneColor())
		{
			return nullptr;
		}

		return &mesh->GetSubMesh(submeshIndex);
	}

	void FoliageChunk::AppendInstances(std::vector<MeshInstanceData>& instances) const
	{
		if (!m_drawCulled)
		{
			instances.insert(instances.end(), m_instances.begin(), m_instances.end());
			return;
		}

		const size_t start = instances.size();
		instances.resize(start + m_visibleScratch.size());
		WriteVisibleInstances(instances.data() + start);
	}

	void FoliageChunk::PrepareInstancedRenderOperation(RenderOperation& operation)
	{
		if (!m_vertexData || !m_indexData)
		{
			return;
		}

		operation.topology = TopologyType::TriangleList;
		operation.vertexData = m_vertexData.get();
		operation.indexData = m_indexData.get();
		operation.material = GetMaterial();
	}

	void FoliageChunk::PrepareRenderOperation(RenderOperation& operation)
	{
		if (!m_vertexData || !m_indexData || !m_instanceBuffer)
		{
			return;
		}

		UploadCulledInstances();
		PrepareInstancedRenderOperation(operation);

		// Set up instanced rendering with the instances that survived culling for this pass
		operation.instanceBuffer = m_drawCulled ? m_culledInstanceBuffer.get() : m_instanceBuffer.get();
		operation.instanceCount = m_drawInstanceCount;
	}

	const Matrix4& FoliageChunk::GetWorldTransform() const
	{
		return Matrix4::Identity;
	}

	float FoliageChunk::GetSquaredViewDepth(const Camera& camera) const
	{
		const Vector3 cameraPos = camera.GetDerivedPosition();
		const Vector3 chunkCenter = GetChunkCenter();
		return (chunkCenter - cameraPos).GetSquaredLength();
	}

	bool FoliageChunk::GetCastsShadows() const
	{
		return m_layer && m_layer->GetSettings().castShadows && IsCastingShadows();
	}

	MaterialPtr FoliageChunk::GetMaterial() const
	{
		if (!m_layer)
		{
			return nullptr;
		}

		const MeshPtr& mesh = m_layer->GetMesh();
		const uint16 submeshIndex = m_layer->GetSubmeshIndex();

		// For authored foliage (trees), prioritize the submesh's own material so that
		// multi-material trees (bark, canopy, etc.) render correctly per-submesh.
		// For procedural foliage (grass), submeshes also have their own materials.
		if (mesh && mesh->GetSubMeshCount() > submeshIndex)
		{
			if (MaterialPtr& subMeshMaterial = mesh->GetSubMesh(submeshIndex).GetMaterial())
			{
				return subMeshMaterial;
			}
		}

		// Fall back to layer material only if the submesh doesn't have one (edge case).
		// This supports an explicit material set on the layer (rare for current use cases).
		if (const MaterialPtr& layerMaterial = m_layer->GetMaterial())
		{
			return layerMaterial;
		}

		return nullptr;
	}
}
