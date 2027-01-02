// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "null_device.h"
#include "scene_graph/foliage_chunk.h"
#include "scene_graph/foliage_layer.h"
#include "scene_graph/foliage_lod_group.h"
#include "scene_graph/instanced_foliage.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/sub_mesh.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	/// A tree with two simplified versions. The files only have to exist, the meshes are made here.
	class TreeFiles final
	{
	public:
		TreeFiles()
			: m_root(std::filesystem::temp_directory_path() / "mmo_instanced_foliage_test")
		{
			GraphicsDevice& device = EnsureNullDevice();
			std::filesystem::create_directories(m_root);
			for (const char* name : { "LevelTree.hmsh", "LevelTree_LOD1.hmsh", "LevelTree_LOD2.hmsh" })
			{
				std::ofstream(m_root / name) << "mesh";

				const MeshPtr mesh = MeshManager::Get().CreateManual(name);
				if (mesh->GetSubMeshCount() > 0)
				{
					continue;
				}
				mesh->SetBounds(AABB(Vector3(-1.0f, 0.0f, -1.0f), Vector3(1.0f, 4.0f, 1.0f)));
				SubMesh& subMesh = mesh->CreateSubMesh();
				subMesh.SetMaterial(std::make_shared<Material>("LevelTreeBark"));
				subMesh.useSharedVertices = false;
				subMesh.vertexData = std::make_unique<VertexData>(&device);
				subMesh.vertexData->vertexCount = 3;
				subMesh.indexData = std::make_unique<IndexData>();
				subMesh.indexData->indexCount = 3;
			}
			AssetRegistry::Initialize(m_root, {});
		}

		~TreeFiles()
		{
			AssetRegistry::Destroy();
			std::error_code error;
			std::filesystem::remove_all(m_root, error);
		}

	private:
		std::filesystem::path m_root;
	};

	InstancedFoliageInstance MakeTree(const uint64 id, const Vector3& position)
	{
		InstancedFoliageInstance tree;
		tree.uniqueId = id;
		tree.meshName = "LevelTree.hmsh";
		tree.position = position;
		return tree;
	}
}

// The minimap baker draws its rocks and bushes with an InstancedFoliage of its own in the scene of
// the open world, which has one for the trees. Both root nodes had the same name, so the baker's
// replaced (destroyed) the one of the world: mmo_edit --bake-minimaps crashed now and then when the
// world's foliage destroyed its freed root node at the end of the job.
TEST_CASE("Two InstancedFoliage can share a scene", "[instanced_foliage]")
{
	GraphicsDevice& device = EnsureNullDevice();

	OctreeScene scene;
	SceneNode& sceneRoot = scene.GetRootSceneNode();

	auto worldFoliage = std::make_unique<InstancedFoliage>(scene, device, 16.0f);

	InstancedFoliageInstance tree;
	tree.uniqueId = 1;
	tree.meshName = "Tree.hmsh";
	REQUIRE(worldFoliage->AddInstance(tree));

	REQUIRE(sceneRoot.GetNumChildren() == 1);
	const Node* const worldRoot = sceneRoot.GetChild(0);
	REQUIRE(worldRoot->GetNumChildren() == 1);

	auto bakerFoliage = std::make_unique<InstancedFoliage>(scene, device, 16.0f);
	REQUIRE(sceneRoot.GetNumChildren() == 2);

	bakerFoliage.reset();
	REQUIRE(sceneRoot.GetNumChildren() == 1);
	CHECK(sceneRoot.GetChild(0) == worldRoot);
	CHECK(worldRoot->GetNumChildren() == 1);

	worldFoliage.reset();
	CHECK(sceneRoot.GetNumChildren() == 0);
}

// A page that streams in changes a few dozen cells. Built in one go, they stop the picture for several frames.
TEST_CASE("Changed cells are rebuilt in as many steps as the caller wants", "[instanced_foliage]")
{
	const TreeFiles files;

	OctreeScene scene;
	InstancedFoliage foliage(scene, GraphicsDevice::Get(), 100.0f);
	for (uint64 id = 1; id <= 3; ++id)
	{
		REQUIRE(foliage.AddInstance(MakeTree(id, Vector3(static_cast<float>(id) * 100.0f + 50.0f, 0.0f, 50.0f))));
	}

	const auto cellsInScene = [&scene]()
	{
		const Node* const root = scene.GetRootSceneNode().GetChild(0);
		size_t count = 0;
		for (uint32 i = 0; i < root->GetNumChildren(); ++i)
		{
			count += root->GetChild(i)->GetNumChildren() > 0 ? 1 : 0;
		}
		return count;
	};

	CHECK(foliage.RebuildDirtyCells(1));
	CHECK(cellsInScene() == 1);
	CHECK_FALSE(foliage.RebuildDirtyCells(2));
	CHECK(cellsInScene() == 3);
	CHECK_FALSE(foliage.RebuildDirtyCells(1));

	// The cells of a page that streams out stay until it is their turn
	foliage.UnloadPage(MakeTree(1, Vector3()).pageIndex, false);
	CHECK(cellsInScene() == 3);
	CHECK(foliage.RebuildDirtyCells(2));
	CHECK(cellsInScene() == 1);
	CHECK_FALSE(foliage.RebuildDirtyCells());
	CHECK(cellsInScene() == 0);
}

// A page of forest has thousands of trees. Removing them all at once held up the frame in which the player crossed into the
// next page.
TEST_CASE("The trees of an unloaded page are removed over several steps", "[instanced_foliage]")
{
	const TreeFiles files;
	OctreeScene scene;
	InstancedFoliage foliage(scene, GraphicsDevice::Get(), 100.0f);

	constexpr uint64 count = 1200;
	const auto addPage = [&foliage]()
	{
		for (uint64 id = 1; id <= count; ++id)
		{
			REQUIRE(foliage.AddInstance(MakeTree(id, Vector3(50.0f, 0.0f, 50.0f))));
		}
	};
	const uint16 page = MakeTree(1, Vector3()).pageIndex;

	InstancedFoliageInstance other = MakeTree(count + 1, Vector3(50.0f, 0.0f, 50.0f));
	other.pageIndex = static_cast<uint16>(page + 1);
	REQUIRE(foliage.AddInstance(other));

	addPage();
	foliage.RebuildDirtyCells();
	foliage.UnloadPage(page, false);

	SECTION("Until only those of other pages are left")
	{
		CHECK(foliage.RebuildDirtyCells(1));
		CHECK(foliage.GetInstanceCount() > 1);

		int steps = 1;
		while (foliage.RebuildDirtyCells(1))
		{
			REQUIRE(++steps < 10);
		}
		CHECK(foliage.GetInstanceCount() == 1);
	}

	SECTION("A page that comes back before that has all its trees")
	{
		CHECK(foliage.RebuildDirtyCells(1));
		addPage();
		foliage.RebuildDirtyCells();
		CHECK(foliage.GetInstanceCount() == count + 1);
	}
}

// Every level of every mesh in every cell is an object of the scene. In a wood two thirds of them draw nothing, and
// visiting them took longer than finding the trees that are drawn.
TEST_CASE("Only the levels of detail that draw something are part of the scene", "[instanced_foliage]")
{
	const TreeFiles files;
	const String full = "LevelTree.hmsh#0", middle = "LevelTree_LOD1.hmsh#0", coarse = "LevelTree_LOD2.hmsh#0";
	using Levels = std::multiset<String>;

	OctreeScene scene;
	InstancedFoliage foliage(scene, GraphicsDevice::Get(), 100.0f);
	REQUIRE(foliage.AddInstance(MakeTree(1, Vector3(50.0f, 0.0f, 50.0f))));
	foliage.RebuildDirtyCells();

	const Node* const cell = scene.GetRootSceneNode().GetChild(0)->GetChild(0);

	// The shadow map of a sun that stands above everything
	Camera* const sun = scene.CreateCamera("Sun");
	sun->SetProjectionType(ProjectionType::Orthographic);
	sun->SetOrthoWindow(2000.0f, 2000.0f);
	sun->SetFarClipDistance(2000.0f);
	SceneNode* const sunNode = scene.GetRootSceneNode().CreateChildSceneNode("Sun", Vector3(0.0f, 1000.0f, 0.0f));
	sunNode->AttachObject(*sun);
	sunNode->SetOrientation(Quaternion(Degree(-90.0f), Vector3::UnitX));

	const auto levelsInScene = [&]()
	{
		scene.UpdateSceneGraph();
		std::vector<ShadowCaster> casters;
		scene.GatherShadowCasters({ ShadowView { sun } }, casters);
		Levels levels;
		for (const ShadowCaster& caster : casters)
		{
			levels.insert(static_cast<const FoliageChunk*>(caster.object)->GetLayer()->GetName());
		}
		CHECK(cell->GetNumChildren() == levels.size()); // The others are not only hidden
		return levels;
	};
	const auto lookFrom = [&](const float distance, const float seconds)
	{
		foliage.UpdateViewDistance(Vector3(50.0f, 0.0f, 50.0f + distance), seconds);
		return levelsInScene();
	};

	// The coarsest one stays for the shadow map of the fog
	CHECK(levelsInScene() == Levels{ full, coarse });
	CHECK(lookFrom(5.0f, 0.0f) == Levels{ full, coarse });
	CHECK(lookFrom(200.0f, 0.0f) == Levels{ coarse });
	CHECK(lookFrom(50.0f, 0.0f) == Levels{ middle, coarse });

	SECTION("two levels share the time of a transition")
	{
		const float radius = AABB(Vector3(-1.0f, 0.0f, -1.0f), Vector3(1.0f, 4.0f, 1.0f)).GetExtents().GetLength();
		const float border = FoliageLodGroup::GetLevelDistance(1, radius);
		lookFrom(5.0f, 0.0f);
		for (float distance = 5.0f; distance < border + 5.0f; distance += 4.0f)
		{
			lookFrom(distance, 0.0f);
		}
		CHECK(lookFrom(border + 5.0f, 0.01f) == Levels{ full, middle, coarse });
		CHECK(lookFrom(border + 5.0f, FoliageLodGroup::FadeSeconds * 1.1f) == Levels{ middle, coarse });
	}

	SECTION("a cell beyond the view distance is gone and comes back with the levels of then")
	{
		foliage.SetViewDistance(300.0f);
		CHECK(lookFrom(600.0f, 0.01f) == Levels{});

		// A tree that is planted meanwhile does not bring it back
		REQUIRE(foliage.AddInstance(MakeTree(2, Vector3(52.0f, 0.0f, 50.0f))));
		foliage.RebuildDirtyCells();
		CHECK(levelsInScene() == Levels{});

		CHECK(lookFrom(5.0f, 0.01f) == Levels{ full, coarse });
	}

	SECTION("hidden plants are gone until they are shown again")
	{
		foliage.SetVisible(false);
		CHECK(lookFrom(5.0f, 0.01f) == Levels{});
		foliage.SetVisible(true);
		CHECK(lookFrom(5.0f, 0.01f) == Levels{ full, coarse });
	}
}
