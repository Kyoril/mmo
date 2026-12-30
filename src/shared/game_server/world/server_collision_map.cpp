// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "server_collision_map.h"
#include "parallel_load.h"

#include "assets/asset_registry.h"
#include "base/chunk_writer.h"
#include "base/macros.h"
#include "binary_io/stream_source.h"
#include "binary_io/reader.h"
#include "game_common/world_entity_loader.h"
#include "game_common/world_foliage.h"
#include "log/default_log_levels.h"
#include "math/quaternion.h"
#include "math/ray.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <unordered_map>

namespace mmo
{
	// ---------------------------------------------------------------------------
	// Chunk magic constants — derived via MakeChunkMagic for guaranteed match.
	// ---------------------------------------------------------------------------

	static const uint32 s_collMagic     = *MakeChunkMagic('COLL');
	static const uint32 s_wmoGroupMagic = *MakeChunkMagic('MOGP');
	static const uint32 s_wmoMeshMagic  = *MakeChunkMagic('MMRF');
	static const uint32 s_wmoChildMagic = *MakeChunkMagic('MCWR');

	// ---------------------------------------------------------------------------
	// AddInstance — compute world AABB and inverse transform, then store.
	// ---------------------------------------------------------------------------

	bool ServerCollisionMap::MakeInstance(std::shared_ptr<AABBTree> tree, const Matrix4& transform,
		const std::string& debugName, CollisionInstance& outInstance)
	{
		// A transform with a zero component in its authored scale is singular, and InverseAffine
		// divides by the determinant without a singularity check — so the inverse comes out full
		// of inf/NaN. Every ray transformed into this instance's local space would then be NaN,
		// and because NaN compares false against everything (including itself) it slips past both
		// the degenerate-segment guards and Ray's own assert. The instance would block or pass
		// rays at random, with no crash and no log line. Dropping it is the honest failure.
		//
		// The criterion is finiteness of the inverse, not the magnitude of the scale: a
		// legitimately shrunken prop has a tiny determinant but a perfectly usable inverse, and
		// must still collide. That leaves extreme non-uniform scales (one axis near zero while
		// the others are astronomically large) as the one degenerate shape this accepts — no
		// authoring path can produce them.
		if (!transform.IsAffine() || !transform.IsFinite())
		{
			WarnRejectedTransform(debugName, "the transform is not affine or not finite");
			return false;
		}

		const Matrix4 invTransform = transform.InverseAffine();
		if (!invTransform.IsFinite())
		{
			WarnRejectedTransform(debugName, "the transform is not invertible (is a scale component zero?)");
			return false;
		}

		outInstance.tree         = std::move(tree);
		outInstance.transform    = transform;
		outInstance.invTransform = invTransform;

		// Compute world-space AABB by transforming the local AABB.
		outInstance.worldBounds = outInstance.tree->GetBoundingBox();
		outInstance.worldBounds.Transform(transform);

		return true;
	}

	void ServerCollisionMap::WarnRejectedTransform(const std::string& debugName, const char* reason)
	{
		if (!m_warnedTransforms.insert(debugName).second)
		{
			return;
		}

		WLOG("ServerCollisionMap: ignoring collision instances of '" << debugName << "' because "
			<< reason << " — they would corrupt line of sight instead of blocking it");
	}

	bool ServerCollisionMap::AddInstance(std::shared_ptr<AABBTree> tree, const Matrix4& transform, const std::string& debugName)
	{
		if (!tree || tree->IsEmpty())
		{
			return false;
		}

		CollisionInstance inst;
		if (!MakeInstance(std::move(tree), transform, debugName, inst))
		{
			return false;
		}

		m_instances.push_back(std::move(inst));
		return true;
	}

	ServerCollisionMap::ServerCollisionMap(std::shared_ptr<const ServerCollisionMap> sharedStatic)
		: m_sharedStatic(std::move(sharedStatic))
	{
	}

	bool ServerCollisionMap::GetDynamicInstanceLocalBounds(const uint64 handle, AABB& out) const
	{
		const auto it = m_dynamicInstances.find(handle);
		if (it == m_dynamicInstances.end() || !it->second.instance.tree)
		{
			return false;
		}

		out = it->second.instance.tree->GetBoundingBox();
		return true;
	}

	bool ServerCollisionMap::AddFoliageInstance(const std::shared_ptr<AABBTree>& tree, const Matrix4& transform, const std::string& debugName)
	{
		return AddInstance(MakeFoliageLineOfSightTree(tree), transform, debugName);
	}

	std::shared_ptr<AABBTree> ServerCollisionMap::MakeFoliageLineOfSightTree(const std::shared_ptr<AABBTree>& tree)
	{
		if (!tree || tree->IsEmpty())
		{
			return nullptr;
		}

		const std::vector<AABBTree::Vertex>& vertices = tree->GetVertices();
		const std::vector<AABBTree::Index>& indices = tree->GetIndices();

		// Keep every triangle that reaches below the trunk height. A triangle spanning the cut
		// is kept whole, so the trunk is never shortened.
		std::vector<AABBTree::Index> trunkIndices;
		trunkIndices.reserve(indices.size());
		for (size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			const float lowestY = std::min({ vertices[indices[i]].y, vertices[indices[i + 1]].y, vertices[indices[i + 2]].y });
			if (lowestY < FoliageLineOfSightTrunkHeight)
			{
				trunkIndices.push_back(indices[i]);
				trunkIndices.push_back(indices[i + 1]);
				trunkIndices.push_back(indices[i + 2]);
			}
		}

		if (trunkIndices.size() == indices.size())
		{
			return tree;
		}

		if (trunkIndices.empty())
		{
			return nullptr;
		}

		// Unreferenced vertices above the cut are harmless: the tree only visits indexed faces.
		auto trunkTree = std::make_shared<AABBTree>();
		trunkTree->Build(vertices, trunkIndices);
		return trunkTree;
	}

	// ---------------------------------------------------------------------------
	// Dynamic instances — toggleable collision for spawned world objects (doors).
	// Single-thread contract: the world server runs its io_service single threaded
	// (maxNetworkThreads = 0), so mutation and LoS queries never race.
	// ---------------------------------------------------------------------------

	uint64 ServerCollisionMap::AddDynamicInstance(std::shared_ptr<AABBTree> tree, const Matrix4& transform, const bool enabled,
		const std::string& debugName)
	{
		if (!tree || tree->IsEmpty())
		{
			return 0;
		}

		DynamicInstance dyn;
		if (!MakeInstance(std::move(tree), transform, debugName, dyn.instance))
		{
			return 0;
		}

		dyn.enabled = enabled;

		const uint64 handle = m_nextDynamicHandle++;
		m_dynamicInstances.emplace(handle, std::move(dyn));

		return handle;
	}

	uint64 ServerCollisionMap::AddDynamicInstanceFromMesh(const std::string& meshPath, const Matrix4& transform, const bool enabled)
	{
		auto it = m_meshTreeCache.find(meshPath);
		if (it == m_meshTreeCache.end())
		{
			it = m_meshTreeCache.emplace(meshPath, LoadMeshTree(meshPath)).first;
		}

		if (!it->second || it->second->IsEmpty())
		{
			return 0;
		}

		return AddDynamicInstance(it->second, transform, enabled, meshPath);
	}

	void ServerCollisionMap::RemoveDynamicInstance(const uint64 handle)
	{
		// Only drops this instance — the AABBTree is shared per mesh path and may still be
		// referenced by other instances and the cache.
		m_dynamicInstances.erase(handle);
	}

	void ServerCollisionMap::SetDynamicInstanceEnabled(const uint64 handle, const bool enabled)
	{
		const auto it = m_dynamicInstances.find(handle);
		if (it != m_dynamicInstances.end())
		{
			it->second.enabled = enabled;
		}
	}

	// ---------------------------------------------------------------------------
	// LoadMeshTree — reads the COLL top-level chunk from a .mesh file.
	// The mesh file layout is a FLAT sequence of top-level chunks:
	//   MESH (version uint32 only — NOT a container for the rest)
	//   VERT, SKEL, COLL, SUBM×N, TAGS  (all at the same level as MESH)
	// ---------------------------------------------------------------------------

	std::shared_ptr<AABBTree> ServerCollisionMap::LoadMeshTree(const std::string& meshPath)
	{
		auto file = AssetRegistry::OpenFile(meshPath);
		if (!file)
		{
			return nullptr;
		}

		io::StreamSource source{ *file };
		io::Reader reader{ source };

		while (reader)
		{
			uint32 chunkId, chunkSize;
			if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)))
			{
				break;
			}

			if (chunkId == s_collMagic)
			{
				auto tree = std::make_shared<AABBTree>();
				reader >> *tree;

				if (reader && !tree->IsEmpty())
				{
					return tree;
				}
				return nullptr;
			}

			reader >> io::skip(chunkSize);
		}

		return nullptr;
	}

	// ---------------------------------------------------------------------------
	// LoadWorldModel — opens a .hwmo file, walks MOGP group chunks and reads the
	// MMRF mesh-ref sub-chunks and the MCWR child world model references.
	// ---------------------------------------------------------------------------

	ServerCollisionMap::WorldModelParts ServerCollisionMap::LoadWorldModel(const std::string& hwmoPath)
	{
		WorldModelParts parts;
		auto file = AssetRegistry::OpenFile(hwmoPath);
		if (!file)
		{
			WLOG("ServerCollisionMap: could not open world model: " << hwmoPath);
			return parts;
		}

		io::StreamSource source{ *file };
		io::Reader reader{ source };

		while (reader)
		{
			uint32 chunkId, chunkSize;
			if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)))
			{
				break;
			}

			const size_t chunkDataStart = reader.getSource()->position();

			if (chunkId == s_wmoGroupMagic)
			{
				// MOGP fixed header is 68 bytes, followed by sub-chunks.
				constexpr size_t k_groupHeaderSize = 68;
				if (chunkSize < k_groupHeaderSize)
				{
					reader >> io::skip(chunkSize);
					continue;
				}

				reader >> io::skip(k_groupHeaderSize);

				const size_t groupEnd = chunkDataStart + chunkSize;

				while (reader && reader.getSource()->position() < groupEnd)
				{
					uint32 subId, subSize;
					if (!(reader >> io::read<uint32>(subId) >> io::read<uint32>(subSize)))
					{
						break;
					}

					if (subId == s_wmoMeshMagic)
					{
						uint32 count = 0;
						reader >> io::read<uint32>(count);

						for (uint32 i = 0; i < count && reader; ++i)
						{
							// meshPath: uint32 pathLen, then (pathLen+1) bytes including null
							uint32 pathLen = 0;
							reader >> io::read<uint32>(pathLen);
							std::string meshPath(pathLen + 1, '\0');
							reader.getSource()->read(&meshPath[0], pathLen + 1);
							if (!meshPath.empty() && meshPath.back() == '\0')
							{
								meshPath.resize(pathLen);
							}

							// name: skip
							uint32 nameLen = 0;
							reader >> io::read<uint32>(nameLen);
							reader >> io::skip(nameLen + 1);

							// material override: skip
							uint32 matLen = 0;
							reader >> io::read<uint32>(matLen);
							reader >> io::skip(matLen + 1);

							// transform + visible flag
							float px, py, pz, rw, rx, ry, rz, sx, sy, sz;
							uint8 visible = 1;
							reader
								>> io::read<float>(px) >> io::read<float>(py) >> io::read<float>(pz)
								>> io::read<float>(rw) >> io::read<float>(rx)
								>> io::read<float>(ry) >> io::read<float>(rz)
								>> io::read<float>(sx) >> io::read<float>(sy) >> io::read<float>(sz)
								>> io::read<uint8>(visible);

							if (!visible || meshPath.empty())
							{
								continue;
							}

							Matrix4 meshRefTransform;
							meshRefTransform.MakeTransform(
								Vector3(px, py, pz),
								Vector3(sx, sy, sz),
								Quaternion(rw, rx, ry, rz));

							parts.meshes.push_back({ std::move(meshPath), meshRefTransform });
						}
					}
					else
					{
						reader >> io::skip(subSize);
					}
				}
			}
			else if (chunkId == s_wmoChildMagic)
			{
				uint32 count = 0;
				reader >> io::read<uint32>(count);

				for (uint32 i = 0; i < count && reader; ++i)
				{
					// wmoPath: uint32 pathLen, then (pathLen+1) bytes including null
					uint32 pathLen = 0;
					reader >> io::read<uint32>(pathLen);
					std::string childPath(pathLen + 1, '\0');
					reader.getSource()->read(&childPath[0], pathLen + 1);
					childPath.resize(pathLen);

					// name: skip
					uint32 nameLen = 0;
					reader >> io::read<uint32>(nameLen);
					reader >> io::skip(nameLen + 1);

					float px, py, pz, rw, rx, ry, rz, sx, sy, sz;
					uint8 visible = 1;
					reader
						>> io::read<float>(px) >> io::read<float>(py) >> io::read<float>(pz)
						>> io::read<float>(rw) >> io::read<float>(rx)
						>> io::read<float>(ry) >> io::read<float>(rz)
						>> io::read<float>(sx) >> io::read<float>(sy) >> io::read<float>(sz)
						>> io::read<uint8>(visible);

					if (!reader || !visible || childPath.empty())
					{
						continue;
					}

					Matrix4 childTransform;
					childTransform.MakeTransform(Vector3(px, py, pz), Vector3(sx, sy, sz), Quaternion(rw, rx, ry, rz));
					parts.children.push_back({ std::move(childPath), childTransform });
				}

				// Stay aligned with the chunk size no matter what the entries consumed
				reader.getSource()->seek(chunkDataStart + chunkSize);
			}
			else
			{
				reader >> io::skip(chunkSize);
			}
		}

		return parts;
	}

	ServerCollisionMap::WorldModels ServerCollisionMap::LoadWorldModels(const std::set<std::string>& paths, const std::atomic<bool>* stop)
	{
		WorldModels models;

		// Level by level: which models are inside others is only known once the others are read.
		std::vector<std::string> pending(paths.begin(), paths.end());
		while (!pending.empty() && !(stop && *stop))
		{
			std::vector<WorldModelParts> loaded(pending.size());
			ParallelLoad(pending.size(), stop, [&](const size_t i) { loaded[i] = LoadWorldModel(pending[i]); });

			std::set<std::string> children;
			for (size_t i = 0; i < pending.size(); ++i)
			{
				for (const WorldModelPart& child : loaded[i].children)
				{
					children.insert(child.path);
				}
				models.emplace(std::move(pending[i]), std::move(loaded[i]));
			}

			pending.clear();
			std::ranges::copy_if(children, std::back_inserter(pending), [&models](const std::string& path) { return !models.contains(path); });
		}
		return models;
	}

	ServerCollisionMap::MeshTrees ServerCollisionMap::LoadMeshTrees(const std::set<std::string>& paths, const std::atomic<bool>* stop)
	{
		const std::vector<std::string> names(paths.begin(), paths.end());
		std::vector<std::shared_ptr<AABBTree>> loaded(names.size());
		ParallelLoad(names.size(), stop, [&](const size_t i) { loaded[i] = LoadMeshTree(names[i]); });

		MeshTrees trees;
		for (size_t i = 0; i < names.size(); ++i)
		{
			trees.emplace(names[i], std::move(loaded[i]));
		}
		return trees;
	}

	void ServerCollisionMap::AddWorldModelInstances(const std::string& hwmoPath,
	                                                 const Matrix4& instanceTransform,
	                                                 const WorldModels& models,
	                                                 const MeshTrees& trees,
	                                                 std::vector<std::string> ancestors)
	{
		if (std::find(ancestors.begin(), ancestors.end(), hwmoPath) != ancestors.end())
		{
			WLOG("ServerCollisionMap: world model " << hwmoPath << " references itself through its child world models, skipped");
			return;
		}

		if (ancestors.size() >= MaxWorldModelChildDepth)
		{
			WLOG("ServerCollisionMap: world model " << hwmoPath << " is nested too deep, skipped");
			return;
		}

		const auto model = models.find(hwmoPath);
		if (model == models.end())
		{
			return;
		}

		for (const WorldModelPart& mesh : model->second.meshes)
		{
			if (const auto tree = trees.find(mesh.path); tree != trees.end())
			{
				AddInstance(tree->second, instanceTransform * mesh.transform, mesh.path);
			}
		}

		ancestors.push_back(hwmoPath);
		for (const WorldModelPart& child : model->second.children)
		{
			AddWorldModelInstances(child.path, instanceTransform * child.transform, models, trees, ancestors);
		}
	}

	// ---------------------------------------------------------------------------
	// Constructor — load all entity placements for the map.
	// ---------------------------------------------------------------------------

	ServerCollisionMap::ServerCollisionMap(const std::string& mapName, const std::atomic<bool>* stop)
	{
		const std::string entityDir = "Worlds/" + mapName + "/" + mapName + "/Entities/";
		const std::vector<std::string> entityFiles = AssetRegistry::ListFiles(entityDir, "wobj");

		if (entityFiles.empty())
		{
			WLOG("ServerCollisionMap: no entity files found under '" << entityDir
				<< "' — collision geometry will not be available for map '" << mapName << "'");
			return;
		}

		DLOG("ServerCollisionMap: loading " << entityFiles.size()
			<< " entity files for map '" << mapName << "'");

		// The files are read by several threads, everything is put together on this one afterwards,
		// in the order of the files.
		std::vector<std::optional<WorldEntityLoader::MapEntity>> placements(entityFiles.size());
		ParallelLoad(entityFiles.size(), stop, [&](const size_t i)
		{
			const auto entityFile = AssetRegistry::OpenFile(entityFiles[i]);
			if (!entityFile)
			{
				return;
			}

			io::StreamSource entitySource{ *entityFile };
			io::Reader entityReader{ entitySource };

			WorldEntityLoader loader;
			if (!loader.Read(entityReader))
			{
				WLOG("ServerCollisionMap: failed to read entity file: " << entityFiles[i]);
				return;
			}
			placements[i] = loader.GetEntity();
		});

		// Authored instanced foliage (trees) — same collision treatment as mesh entities, but stored
		// per-page as .hfol files holding many instances each.
		const std::string foliageDir = "Worlds/" + mapName + "/" + mapName + "/Foliage/";
		const std::vector<std::string> foliageFiles = AssetRegistry::ListFiles(foliageDir, "hfol");
		std::vector<std::optional<std::vector<FoliageInstance>>> foliagePages(foliageFiles.size());
		std::atomic<uint32> foliageInstanceCount{ 0 };
		ParallelLoad(foliageFiles.size(), stop, [&](const size_t i)
		{
			const auto foliageFile = AssetRegistry::OpenFile(foliageFiles[i]);
			if (!foliageFile)
			{
				return;
			}

			io::StreamSource foliageSource{ *foliageFile };
			io::Reader foliageReader{ foliageSource };

			WorldFoliageLoader foliageLoader;
			if (!foliageLoader.Read(foliageReader))
			{
				WLOG("ServerCollisionMap: failed to read foliage file: " << foliageFiles[i]);
				return;
			}

			// Honor the per-instance collision flag - decorative foliage stays walkable server-side.
			std::vector<FoliageInstance> instances = foliageLoader.TakeInstances();
			foliageInstanceCount += static_cast<uint32>(instances.size());
			std::erase_if(instances, [](const FoliageInstance& instance) { return !instance.collides; });
			foliagePages[i] = std::move(instances);
		});

		std::set<std::string> modelPaths;
		std::set<std::string> meshPaths;
		std::set<std::string> foliageMeshPaths;
		for (const auto& placement : placements)
		{
			if (placement)
			{
				(placement->entityType == WorldEntityType::WorldModel ? modelPaths : meshPaths).insert(placement->meshName);
			}
		}
		for (const auto& page : foliagePages)
		{
			if (page)
			{
				for (const FoliageInstance& instance : *page)
				{
					foliageMeshPaths.insert(instance.meshName);
				}
			}
		}

		const WorldModels models = LoadWorldModels(modelPaths, stop);
		for (const auto& [path, parts] : models)
		{
			for (const WorldModelPart& mesh : parts.meshes)
			{
				meshPaths.insert(mesh.path);
			}
		}
		meshPaths.insert(foliageMeshPaths.begin(), foliageMeshPaths.end());
		const MeshTrees trees = LoadMeshTrees(meshPaths, stop);
		if (stop && *stop)
		{
			return;
		}

		uint32 meshCount = 0, wmoCount = 0;
		uint32 meshWithCollision = 0, wmoWithCollision = 0;
		uint32 foliageWithCollision = 0;
		const uint32 readFailCount = static_cast<uint32>(std::ranges::count_if(placements, [](const auto& placement) { return !placement; }) + std::ranges::count_if(foliagePages, [](const auto& page) { return !page; }));

		for (const auto& placement : placements)
		{
			if (!placement)
			{
				continue;
			}

			Matrix4 instanceTransform;
			instanceTransform.MakeTransform(placement->position, placement->scale, placement->rotation);

			if (placement->entityType == WorldEntityType::WorldModel)
			{
				++wmoCount;
				const size_t before = m_instances.size();
				AddWorldModelInstances(placement->meshName, instanceTransform, models, trees);
				if (m_instances.size() > before)
				{
					++wmoWithCollision;
				}
			}
			else
			{
				++meshCount;
				if (AddInstance(trees.at(placement->meshName), instanceTransform, placement->meshName))
				{
					++meshWithCollision;
				}
			}
		}

		// Foliage only blocks line of sight with its trunk, so it gets filtered trees of its own:
		// the same mesh placed as an entity still blocks with all of it.
		MeshTrees foliageTrees;
		for (const std::string& path : foliageMeshPaths)
		{
			foliageTrees.emplace(path, MakeFoliageLineOfSightTree(trees.at(path)));
		}

		for (const auto& page : foliagePages)
		{
			if (!page)
			{
				continue;
			}

			for (const FoliageInstance& instance : *page)
			{
				Matrix4 instanceTransform;
				instanceTransform.MakeTransform(instance.position, instance.scale, instance.rotation);

				if (AddInstance(foliageTrees.at(instance.meshName), instanceTransform, instance.meshName))
				{
					++foliageWithCollision;
				}
			}
		}

		if (foliageInstanceCount > 0)
		{
			DLOG("ServerCollisionMap: " << foliageInstanceCount << " foliage instances ("
				<< foliageWithCollision << " with collision)");
		}

		DLOG("ServerCollisionMap: " << meshCount << " mesh entities (" << meshWithCollision
			<< " with collision), " << wmoCount << " WMO entities (" << wmoWithCollision
			<< " with collision), " << readFailCount << " read failures");

		BuildIndex();

		if (m_instances.empty())
		{
			WLOG("ServerCollisionMap: no collision instances for map '" << mapName << "'");
		}
		else
		{
			DLOG("ServerCollisionMap: " << m_instances.size()
				<< " collision instances ready for map '" << mapName << "'");
		}
	}

	// ---------------------------------------------------------------------------
	// Ray testing
	// ---------------------------------------------------------------------------

	namespace
	{
		/// Squared length below which a line of sight segment is considered degenerate.
		/// Matches the threshold used by nav::Map::LineOfSightEx (1 cm).
		constexpr float s_minLosSegmentLengthSq = 0.0001f;

		/// A segment this short has no meaningful direction to normalize, and no geometry can
		/// fit between its two ends — so the two points always see each other. Two units standing
		/// on the exact same spot (e.g. an add summoned at its summoner's position) hit this.
		bool isDegenerateSegment(const Vector3& from, const Vector3& to)
		{
			return (to - from).GetSquaredLength() < s_minLosSegmentLengthSq;
		}

		/// Static world geometry is closed, so its back faces are skipped. Dynamic instances
		/// (doors, barriers) are tested from both sides: their art is often a single-sided
		/// plane, and a closed door must block sight from the far side as well.
		constexpr RaycastFlags s_staticRayFlags = raycast_flags::IgnoreBackface;
		constexpr RaycastFlags s_dynamicRayFlags = raycast_flags::None;

		/// The area a ray passes through, a little larger than exact: the index only selects what the exact tests
		/// look at, so it must never leave out what they would hit because of a rounding error.
		AABB getRayArea(const Vector3& from, const Vector3& to)
		{
			constexpr float margin = 0.1f;
			return AABB(
				Vector3(std::min(from.x, to.x) - margin, std::min(from.y, to.y) - margin, std::min(from.z, to.z) - margin),
				Vector3(std::max(from.x, to.x) + margin, std::max(from.y, to.y) + margin, std::max(from.z, to.z) + margin));
		}

		/// Tests a single collision instance for any intersection with the given world ray.
		bool instanceBlocksRay(const CollisionInstance& inst, const Ray& worldRay, const Vector3& from, const Vector3& to,
			const RaycastFlags flags)
		{
			// Fast world-AABB rejection.
			const auto [aabbHit, aabbT] = worldRay.IntersectsAABB(inst.worldBounds);
			if (!aabbHit || aabbT > worldRay.GetLength())
			{
				return false;
			}

			// Transform ray to local (mesh) space.
			const Vector3 localFrom = inst.invTransform * from;
			const Vector3 localTo   = inst.invTransform * to;

			if (localFrom == localTo)
			{
				return false;
			}

			Ray localRay(localFrom, localTo);
			return inst.tree->IntersectRay(localRay, nullptr,
				static_cast<RaycastFlags>(raycast_flags::EarlyExit | flags));
		}

		/// Tests a single collision instance and tracks the closest world-space hit.
		void intersectInstanceEx(const CollisionInstance& inst, const Ray& worldRay, const Vector3& from,
			const Vector3& to, const float worldLen, const RaycastFlags flags, float& closestWorldT, Vector3& hitPoint, bool& blocked)
		{
			const auto [aabbHit, aabbT] = worldRay.IntersectsAABB(inst.worldBounds);
			if (!aabbHit || aabbT > worldLen * closestWorldT)
			{
				return;
			}

			const Vector3 localFrom = inst.invTransform * from;
			const Vector3 localTo   = inst.invTransform * to;

			if (localFrom == localTo)
			{
				return;
			}

			Ray localRay(localFrom, localTo);
			if (!inst.tree->IntersectRay(localRay, nullptr, flags))
			{
				return;
			}

			// Reconstruct world-space hit point via the forward transform.
			const Vector3 localHit = localFrom + (localTo - localFrom) * localRay.hitDistance;
			const Vector3 worldHit = inst.transform * localHit;
			const float worldT = (worldLen > 0.f)
				? (worldHit - from).GetLength() / worldLen
				: 0.f;

			if (worldT < closestWorldT)
			{
				closestWorldT = worldT;
				hitPoint = worldHit;
				blocked = true;
			}
		}
	}

	void ServerCollisionMap::BuildIndex()
	{
		std::vector<AABB> bounds;
		bounds.reserve(m_instances.size());
		for (const CollisionInstance& instance : m_instances)
		{
			bounds.push_back(instance.worldBounds);
		}
		m_index.Build(bounds);
	}

	bool ServerCollisionMap::LineOfSight(const Vector3& from, const Vector3& to) const
	{
		if (m_instances.empty() && m_dynamicInstances.empty() && !m_sharedStatic)
		{
			return true;
		}

		if (isDegenerateSegment(from, to))
		{
			return true;
		}

		const Ray worldRay(from, to);

		if (m_sharedStatic && !m_sharedStatic->LineOfSight(from, to))
		{
			return false; // blocked by shared static geometry
		}

		const auto isClear = [&](const size_t index) { return !instanceBlocksRay(m_instances[index], worldRay, from, to, s_staticRayFlags); };
		if (!m_index.Visit(getRayArea(from, to), isClear))
		{
			return false; // blocked
		}

		for (size_t i = m_index.GetCount(); i < m_instances.size(); ++i)
		{
			if (!isClear(i))
			{
				return false; // blocked
			}
		}

		for (const auto& [handle, dyn] : m_dynamicInstances)
		{
			if (dyn.enabled && instanceBlocksRay(dyn.instance, worldRay, from, to, s_dynamicRayFlags))
			{
				return false; // blocked
			}
		}

		return true;
	}

	bool ServerCollisionMap::LineOfSightEx(const Vector3& from, const Vector3& to, Vector3& hitPoint) const
	{
		hitPoint = to;

		if (m_instances.empty() && m_dynamicInstances.empty() && !m_sharedStatic)
		{
			return true;
		}

		if (isDegenerateSegment(from, to))
		{
			return true;
		}

		const Ray worldRay(from, to);
		const float worldLen = worldRay.GetLength();

		float closestWorldT = 1.0f;
		bool blocked = false;

		if (m_sharedStatic)
		{
			Vector3 sharedHit;
			if (!m_sharedStatic->LineOfSightEx(from, to, sharedHit))
			{
				const float sharedT = worldLen > 0.f ? (sharedHit - from).GetLength() / worldLen : 0.f;
				if (sharedT < closestWorldT)
				{
					closestWorldT = sharedT;
					hitPoint = sharedHit;
					blocked = true;
				}
			}
		}

		// In the order of the instances: of two hits at the same distance the first one counts.
		std::vector<uint32> nearby;
		m_index.Visit(getRayArea(from, to), [&nearby](const uint32 index)
		{
			nearby.push_back(index);
			return true;
		});
		std::ranges::sort(nearby);
		for (const uint32 index : nearby)
		{
			intersectInstanceEx(m_instances[index], worldRay, from, to, worldLen, s_staticRayFlags, closestWorldT, hitPoint, blocked);
		}

		for (size_t i = m_index.GetCount(); i < m_instances.size(); ++i)
		{
			intersectInstanceEx(m_instances[i], worldRay, from, to, worldLen, s_staticRayFlags, closestWorldT, hitPoint, blocked);
		}

		for (const auto& [handle, dyn] : m_dynamicInstances)
		{
			if (dyn.enabled)
			{
				intersectInstanceEx(dyn.instance, worldRay, from, to, worldLen, s_dynamicRayFlags, closestWorldT, hitPoint, blocked);
			}
		}

		return !blocked;
	}
}
