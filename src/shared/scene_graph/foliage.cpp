// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage.h"
#include "base/render_clock.h"
#include "camera.h"
#include "scene.h"
#include "scene_node.h"
#include "base/profiler.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace mmo
{
	Foliage::Foliage(Scene& scene, GraphicsDevice& device)
		: m_scene(scene)
		, m_device(device)
	{
		// Create root node for foliage
		m_rootNode = &m_scene.CreateSceneNode("FoliageRoot");
		m_scene.GetRootSceneNode().AddChild(*m_rootNode);

		// Set default bounds (can be overridden)
		m_bounds = AABB(
			Vector3(-1000.0f, -100.0f, -1000.0f),
			Vector3(1000.0f, 500.0f, 1000.0f)
		);
	}

	Foliage::~Foliage()
	{
		Clear();

		// Remove root node from scene
		if (m_rootNode)
		{
			m_scene.DestroySceneNode(*m_rootNode);
			m_rootNode = nullptr;
		}
	}

	void Foliage::SetSettings(const FoliageSettings& settings)
	{
		const bool chunkSizeChanged = m_settings.chunkSize != settings.chunkSize;
		m_settings = settings;

		// If chunk size changed, we need to rebuild everything
		if (chunkSizeChanged)
		{
			m_needsRebuild = true;
		}
	}

	void Foliage::SetTerrainSampleCallback(TerrainSampleCallback callback)
	{
		m_terrainSample = std::move(callback);
	}

	void Foliage::AddLayer(const FoliageLayerPtr& layer)
	{
		if (!layer)
		{
			WLOG("Foliage::AddLayer - null layer provided");
			return;
		}

		// Check for duplicate names
		for (const auto& existing : m_layers)
		{
			if (existing->GetName() == layer->GetName())
			{
				WLOG("Foliage::AddLayer - duplicate layer name: " << layer->GetName());
				return;
			}
		}

		m_layers.push_back(layer);

		// Only the new layer needs chunks. Throwing the others away as well would let all the grass vanish
		// and grow back over many frames whenever a page with a layer of its own streams in.
		InvalidateActiveChunks();
	}

	bool Foliage::RemoveLayer(const String& name)
	{
		for (auto it = m_layers.begin(); it != m_layers.end(); ++it)
		{
			if ((*it)->GetName() == name)
			{
				// Remove all chunks for this layer. They leave the scene in the next updates: a page that streams out takes
				// several layers along, and all their chunks at once took up to 13 ms.
				const FoliageLayer* layer = it->get();
				for (auto chunkIt = m_chunks.begin(); chunkIt != m_chunks.end();)
				{
					if (chunkIt->first.first == layer)
					{
						m_retiredChunks.push_back(std::move(chunkIt->second));
						chunkIt = m_chunks.erase(chunkIt);
					}
					else
					{
						++chunkIt;
					}
				}

				m_activeChunks.erase(std::remove_if(m_activeChunks.begin(), m_activeChunks.end(),
					[layer](const FoliageChunkPtr& chunk) { return chunk->GetLayer().get() == layer; }), m_activeChunks.end());
				m_missingChunks.erase(std::remove_if(m_missingChunks.begin(), m_missingChunks.end(),
					[layer](const MissingChunk& missing) { return missing.layer.get() == layer; }), m_missingChunks.end());

				m_layers.erase(it);
				return true;
			}
		}

		return false;
	}

	FoliageLayerPtr Foliage::GetLayer(const String& name) const
	{
		for (const auto& layer : m_layers)
		{
			if (layer->GetName() == name)
			{
				return layer;
			}
		}
		return nullptr;
	}

	void Foliage::Clear()
	{
		for (const FoliageChunkPtr& chunk : m_retiredChunks)
		{
			DetachChunk(*chunk);
		}
		m_retiredChunks.clear();

		// Detach all chunks from scene
		for (auto& [key, chunk] : m_chunks)
		{
			DetachChunk(*chunk);
		}

		m_chunks.clear();
		m_activeChunks.clear();
		m_missingChunks.clear();
		m_distantChunks.clear();
		m_activeCenter.reset();
		m_layers.clear();
	}

	void Foliage::Update(Camera& camera)
	{
		PROFILE_SCOPE("Foliage::Update");

		const auto start = std::chrono::steady_clock::now();
		const auto isOverBudget = [this, start](const float share)
		{
			return !RenderClock::IsFixed() && m_settings.rebuildBudgetMs > 0.0f &&
				std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count() >= m_settings.rebuildBudgetMs * share;
		};

		while (!m_retiredChunks.empty())
		{
			DetachChunk(*m_retiredChunks.back());
			m_retiredChunks.pop_back();

			if (isOverBudget(0.5f))
			{
				break;
			}
		}

		if (!m_visible || m_layers.empty())
		{
			return;
		}

		// Check if we need a full rebuild
		if (m_needsRebuild)
		{
			RebuildAll();
			m_needsRebuild = false;
		}

		// Check if any layers are dirty
		for (const auto& layer : m_layers)
		{
			if (layer->IsDirty())
			{
				// Rebuild chunks for this layer
				for (auto& [key, chunk] : m_chunks)
				{
					if (key.first == layer.get())
					{
						chunk->MarkNeedsRebuild();
					}
				}
				layer->ClearDirty();
				m_hasPendingRebuilds = true;
			}
		}

		// Update active chunks based on camera position
		UpdateActiveChunks(camera);

		// Walking into new ground needs a chunk of every layer there. All of them at once took up to 20 ms.
		while (!m_missingChunks.empty())
		{
			const MissingChunk missing = std::move(m_missingChunks.back());
			m_missingChunks.pop_back();
			m_activeChunks.push_back(CreateChunk(missing.key.x, missing.key.z, missing.layer));

			if (isOverBudget(0.5f))
			{
				break;
			}
		}

		while (!m_distantChunks.empty())
		{
			if (const auto it = m_chunks.find(m_distantChunks.back()); it != m_chunks.end())
			{
				DetachChunk(*it->second);
				m_chunks.erase(it);
			}
			m_distantChunks.pop_back();

			if (isOverBudget(0.5f))
			{
				break;
			}
		}

		// Build/rebuild the chunks that need it, nearest first and within the time budget. A page
		// streaming in marks a whole layer dirty, and regenerating every chunk of it at once stalled
		// the frame for 70-100 ms; stale chunks keep their old instances until their turn.
		if (!m_hasPendingRebuilds)
		{
			return;
		}

		m_pendingRebuilds.clear();
		for (const auto& chunk : m_activeChunks)
		{
			if (chunk->NeedsRebuild() && chunk->GetLayer())
			{
				m_pendingRebuilds.push_back(chunk.get());
			}
		}

		if (m_pendingRebuilds.empty())
		{
			m_hasPendingRebuilds = false;
			return;
		}

		int32 cameraChunkX, cameraChunkZ;
		WorldToChunk(camera.GetDerivedPosition(), cameraChunkX, cameraChunkZ);
		const auto distanceSq = [cameraChunkX, cameraChunkZ](const FoliageChunk* chunk)
		{
			const int32 dx = chunk->GetChunkX() - cameraChunkX;
			const int32 dz = chunk->GetChunkZ() - cameraChunkZ;
			return dx * dx + dz * dz;
		};
		std::stable_sort(m_pendingRebuilds.begin(), m_pendingRebuilds.end(), [&distanceSq](const FoliageChunk* a, const FoliageChunk* b)
		{
			return distanceSq(a) < distanceSq(b);
		});

		for (FoliageChunk* chunk : m_pendingRebuilds)
		{
			chunk->ClearInstances();
			GenerateChunkInstances(*chunk, *chunk->GetLayer());
			chunk->BuildBuffers(m_device);
			UpdateChunkInScene(*chunk);

			if (isOverBudget(1.0f))
			{
				break;
			}
		}
	}

	void Foliage::RebuildAll()
	{
		PROFILE_SCOPE("Foliage::RebuildAll");

		// Clear all existing chunks
		for (auto& [key, chunk] : m_chunks)
		{
			DetachChunk(*chunk);
		}

		m_chunks.clear();
		m_activeChunks.clear();
		m_missingChunks.clear();
		m_distantChunks.clear();

		// Force update on next frame
		InvalidateActiveChunks();
	}

	void Foliage::InvalidateActiveChunks()
	{
		// Force UpdateActiveChunks() to run fully on the next Update() instead of early-returning
		// because the camera hasn't moved.
		m_activeCenter.reset();
	}

	void Foliage::RebuildRegion(const AABB& region)
	{
		// Find chunks that intersect this region
		int32 minChunkX, minChunkZ, maxChunkX, maxChunkZ;
		WorldToChunk(region.min, minChunkX, minChunkZ);
		WorldToChunk(region.max, maxChunkX, maxChunkZ);

		for (auto& [key, chunk] : m_chunks)
		{
			const ChunkKey& chunkKey = key.second;
			if (chunkKey.x >= minChunkX && chunkKey.x <= maxChunkX &&
				chunkKey.z >= minChunkZ && chunkKey.z <= maxChunkZ)
			{
				chunk->MarkNeedsRebuild();
			}
		}
		m_hasPendingRebuilds = true;
	}

	size_t Foliage::GetTotalInstanceCount() const
	{
		size_t total = 0;
		for (const auto& chunk : m_activeChunks)
		{
			total += chunk->GetInstanceCount();
		}
		return total;
	}

	void Foliage::SetVisible(const bool visible)
	{
		if (m_visible == visible)
		{
			return;
		}

		m_visible = visible;

		// Update visibility of all chunks
		for (auto& [key, chunk] : m_chunks)
		{
			chunk->SetVisible(visible);
		}
		for (const FoliageChunkPtr& chunk : m_retiredChunks)
		{
			chunk->SetVisible(visible);
		}
	}

	void Foliage::SetBounds(const AABB& bounds)
	{
		m_bounds = bounds;
		m_needsRebuild = true;
	}

	void Foliage::GenerateChunkInstances(FoliageChunk& chunk, const FoliageLayer& layer)
	{
		if (!m_terrainSample)
		{
			return;
		}

		const auto& settings = layer.GetSettings();
		const float chunkSize = m_settings.chunkSize;
		const float density = settings.density * m_settings.globalDensityMultiplier;

		if (density <= 0.0f)
		{
			return;
		}

		// Calculate world position of chunk
		const float chunkWorldX = static_cast<float>(chunk.GetChunkX()) * chunkSize;
		const float chunkWorldZ = static_cast<float>(chunk.GetChunkZ()) * chunkSize;

		// Check if chunk is within bounds
		const AABB chunkBounds(
			Vector3(chunkWorldX, m_bounds.min.y, chunkWorldZ),
			Vector3(chunkWorldX + chunkSize, m_bounds.max.y, chunkWorldZ + chunkSize)
		);

		if (!m_bounds.Intersects(chunkBounds))
		{
			return;
		}

		// Calculate number of instances based on density
		const float area = chunkSize * chunkSize;
		const int32 instanceCount = static_cast<int32>(area * density);

		if (instanceCount <= 0)
		{
			return;
		}

		// Setup random number generator
		const uint32 seed = settings.randomSeed != 0 
			? settings.randomSeed 
			: static_cast<uint32>(chunk.GetChunkX() * 73856093 ^ chunk.GetChunkZ() * 19349663);
		std::mt19937 rng(seed);
		std::uniform_real_distribution<float> posDist(0.0f, chunkSize);
		std::uniform_real_distribution<float> unitDist(0.0f, 1.0f);

		const int32 terrainLayerIndex = settings.terrainLayerIndex;

		// Generate instances
		for (int32 i = 0; i < instanceCount; ++i)
		{
			// Random position within chunk
			const float localX = posDist(rng);
			const float localZ = posDist(rng);
			const float worldX = chunkWorldX + localX;
			const float worldZ = chunkWorldZ + localZ;

			// Sample terrain (height, normal, material, coverage)
			FoliagePlacementSample sample;
			if (!m_terrainSample(worldX, worldZ, sample) || !sample.valid)
			{
				continue;
			}

			// Gate by bound terrain material.
			if (settings.terrainMaterial != nullptr && sample.baseMaterial != settings.terrainMaterial)
			{
				continue;
			}

			// Gate by bound terrain layer coverage. Coverage also tapers density at layer edges:
			// a candidate is kept with probability equal to the coverage value.
			if (terrainLayerIndex >= 0 && terrainLayerIndex < 4)
			{
				const float coverage = sample.coverage[terrainLayerIndex];
				if (coverage < settings.minCoverage)
				{
					continue;
				}

				if (unitDist(rng) > coverage)
				{
					continue;
				}
			}

			const float height = sample.height;
			const Vector3& normal = sample.normal;

			// Calculate slope angle
			const float slopeAngle = std::acos(std::clamp(normal.y, -1.0f, 1.0f)) * (180.0f / 3.14159265f);

			// Check placement validity
			const Vector3 position(worldX, height, worldZ);
			if (!layer.IsValidPlacement(position, slopeAngle))
			{
				continue;
			}

			// Generate random scale and rotation
			const float scale = const_cast<FoliageLayer&>(layer).GenerateRandomScale(rng);
			const float yaw = const_cast<FoliageLayer&>(layer).GenerateRandomYaw(rng);

			// Build world transform matrix
			Matrix4 worldMatrix = Matrix4::Identity;

			// Apply scale
			Matrix4 scaleMatrix = Matrix4::Identity;
			scaleMatrix[0][0] = scale;
			scaleMatrix[1][1] = scale;
			scaleMatrix[2][2] = scale;

			// Apply rotation
			Matrix4 rotationMatrix = Matrix4::Identity;
			if (yaw != 0.0f)
			{
				const float cosYaw = std::cos(yaw);
				const float sinYaw = std::sin(yaw);
				rotationMatrix[0][0] = cosYaw;
				rotationMatrix[0][2] = sinYaw;
				rotationMatrix[2][0] = -sinYaw;
				rotationMatrix[2][2] = cosYaw;
			}

			// Apply normal alignment if enabled
			if (settings.alignToNormal && normal.y < 0.999f)
			{
				// Create rotation to align Y-up with surface normal
				const Vector3 up(0.0f, 1.0f, 0.0f);
				const Vector3 axis = up.Cross(normal);
				const float axisLen = axis.GetLength();

				if (axisLen > 0.001f)
				{
					const Vector3 axisNorm = axis / axisLen;
					const float angle = std::acos(std::clamp(up.Dot(normal), -1.0f, 1.0f));
					
					// Rodrigues' rotation formula
					const float c = std::cos(angle);
					const float s = std::sin(angle);
					const float t = 1.0f - c;
					
					Matrix4 alignMatrix = Matrix4::Identity;
					alignMatrix[0][0] = t * axisNorm.x * axisNorm.x + c;
					alignMatrix[0][1] = t * axisNorm.x * axisNorm.y - s * axisNorm.z;
					alignMatrix[0][2] = t * axisNorm.x * axisNorm.z + s * axisNorm.y;
					alignMatrix[1][0] = t * axisNorm.x * axisNorm.y + s * axisNorm.z;
					alignMatrix[1][1] = t * axisNorm.y * axisNorm.y + c;
					alignMatrix[1][2] = t * axisNorm.y * axisNorm.z - s * axisNorm.x;
					alignMatrix[2][0] = t * axisNorm.x * axisNorm.z - s * axisNorm.y;
					alignMatrix[2][1] = t * axisNorm.y * axisNorm.z + s * axisNorm.x;
					alignMatrix[2][2] = t * axisNorm.z * axisNorm.z + c;

					rotationMatrix = alignMatrix * rotationMatrix;
				}
			}

			// Apply translation
			Matrix4 translationMatrix = Matrix4::Identity;
			translationMatrix[0][3] = position.x;
			translationMatrix[1][3] = position.y;
			translationMatrix[2][3] = position.z;

			// Combine: Translation * Rotation * Scale
			worldMatrix = translationMatrix * rotationMatrix * scaleMatrix;

			// Add instance
			FoliageInstanceData instanceData;
			instanceData.worldMatrix = worldMatrix;
			// Ground colour in RGB. Alpha stays 1: a ground-matched mesh carries its own per-vertex
			// data there (blade height), which the vertex shader multiplies by this tint.
			instanceData.color = Vector4(sample.color.x, sample.color.y, sample.color.z, 1.0f);
			chunk.AddInstance(instanceData);
		}
	}

	FoliageChunkPtr Foliage::CreateChunk(const int32 chunkX, const int32 chunkZ, const FoliageLayerPtr& layer)
	{
		auto chunk = std::make_shared<FoliageChunk>(
			*this,
			layer,
			chunkX,
			chunkZ,
			m_settings.chunkSize
		);

		chunk->SetScene(&m_scene);

		m_chunks[LayerChunkKey(layer.get(), ChunkKey{ chunkX, chunkZ })] = chunk;
		m_hasPendingRebuilds = true;
		return chunk;
	}

	void Foliage::UpdateChunkInScene(FoliageChunk& chunk)
	{
		if (!chunk.HasInstances())
		{
			DetachChunk(chunk);
			return;
		}

		if (chunk.GetParentNode())
		{
			return;
		}

		const String nodeName = "FoliageChunk_" + chunk.GetLayer()->GetName() + "_" +
			std::to_string(chunk.GetChunkX()) + "_" + std::to_string(chunk.GetChunkZ()) + "_" + std::to_string(m_createdNodes++);
		SceneNode& chunkNode = m_scene.CreateSceneNode(nodeName);
		m_rootNode->AddChild(chunkNode);
		chunkNode.AttachObject(chunk);
	}

	void Foliage::WorldToChunk(const Vector3& worldPos, int32& chunkX, int32& chunkZ) const
	{
		chunkX = static_cast<int32>(std::floor(worldPos.x / m_settings.chunkSize));
		chunkZ = static_cast<int32>(std::floor(worldPos.z / m_settings.chunkSize));
	}

	void Foliage::UpdateActiveChunks(Camera& camera)
	{
		PROFILE_SCOPE("Foliage::UpdateActiveChunks");

		const Vector3 cameraPos = camera.GetDerivedPosition();

		// Get camera's chunk coordinates
		int32 cameraChunkX, cameraChunkZ;
		WorldToChunk(cameraPos, cameraChunkX, cameraChunkZ);

		// What is in reach only depends on the camera's chunk. The distance keeps a camera that swings over
		// the border of two chunks from gathering them again and again.
		const ChunkKey cameraChunk{ cameraChunkX, cameraChunkZ };
		if (m_activeCenter && (*m_activeCenter == cameraChunk ||
			(cameraPos - m_lastCameraPosition).GetLength() < m_settings.chunkSize * 0.25f))
		{
			return;
		}

		m_lastCameraPosition = cameraPos;
		m_activeCenter = cameraChunk;
		m_hasPendingRebuilds = true;

		// Clear current active chunks
		m_activeChunks.clear();
		m_missingChunks.clear();

		// Load chunks within radius
		const int32 radius = m_settings.loadRadius;
		for (int32 dz = -radius; dz <= radius; ++dz)
		{
			for (int32 dx = -radius; dx <= radius; ++dx)
			{
				const int32 chunkX = cameraChunkX + dx;
				const int32 chunkZ = cameraChunkZ + dz;

				// Calculate distance from camera chunk
				const float dist = std::sqrt(static_cast<float>(dx * dx + dz * dz));
				if (dist > static_cast<float>(radius))
				{
					continue;
				}

				const ChunkKey key{ chunkX, chunkZ };
				for (const auto& layer : m_layers)
				{
					if (const auto it = m_chunks.find(LayerChunkKey(layer.get(), key)); it != m_chunks.end())
					{
						m_activeChunks.push_back(it->second);
					}
					else
					{
						m_missingChunks.push_back({ layer, key, dx * dx + dz * dz });
					}
				}
			}
		}

		std::stable_sort(m_missingChunks.begin(), m_missingChunks.end(), [](const MissingChunk& a, const MissingChunk& b)
		{
			return a.distanceSq > b.distanceSq;
		});

		FindDistantChunks(cameraChunkX, cameraChunkZ);
	}

	void Foliage::FindDistantChunks(const int32 cameraChunkX, const int32 cameraChunkZ)
	{
		const int32 unloadRadius = m_settings.loadRadius + 2;

		m_distantChunks.clear();
		for (const auto& [key, chunk] : m_chunks)
		{
			const int32 dx = key.second.x - cameraChunkX;
			const int32 dz = key.second.z - cameraChunkZ;
			if (dx * dx + dz * dz > unloadRadius * unloadRadius)
			{
				m_distantChunks.push_back(key);
			}
		}
	}

	void Foliage::DetachChunk(FoliageChunk& chunk)
	{
		if (!chunk.GetParentNode())
		{
			return;
		}

		SceneNode* node = chunk.GetParentSceneNode();
		chunk.DetachFromParent();
		if (node)
		{
			m_scene.DestroySceneNode(*node);
		}
	}
}
