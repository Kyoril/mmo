// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"

#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "scene_graph/camera.h"
#include "scene_graph/foliage.h"
#include "scene_graph/mesh.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/sub_mesh.h"

#include <memory>

using namespace mmo;

namespace
{
	FoliageLayerPtr MakeGrassLayer(const String& name)
	{
		GraphicsDevice& device = test::EnsureNullDevice();

		auto mesh = std::make_shared<Mesh>(name);
		mesh->SetBounds(AABB(Vector3(-0.5f, 0.0f, -0.5f), Vector3(0.5f, 1.0f, 0.5f)));
		SubMesh& subMesh = mesh->CreateSubMesh();
		subMesh.SetMaterial(std::make_shared<Material>(name));
		subMesh.useSharedVertices = false;
		subMesh.vertexData = std::make_unique<VertexData>(&device);
		subMesh.vertexData->vertexCount = 3;
		subMesh.indexData = std::make_unique<IndexData>();
		subMesh.indexData->indexCount = 3;

		auto layer = std::make_shared<FoliageLayer>(name, mesh);
		layer->GetSettings().density = 0.1f;
		return layer;
	}

	/// Grass on flat ground around a camera at the origin. The time budget is so small that every update
	/// builds a single chunk, like a slow machine does.
	struct StreamedGrass
	{
		StreamedGrass()
			: foliage(scene, device)
			, camera(scene.CreateCamera("GrassCamera"))
		{
			scene.GetRootSceneNode().AttachObject(*camera);

			FoliageSettings settings;
			settings.loadRadius = 2;
			settings.rebuildBudgetMs = 0.000001f;
			foliage.SetSettings(settings);
			foliage.SetTerrainSampleCallback([this](const float x, float, FoliagePlacementSample& sample)
			{
				sample.valid = x < groundEndX;
				return sample.valid;
			});
		}

		void UpdateUntilComplete()
		{
			for (int i = 0; i < 100; ++i)
			{
				foliage.Update(*camera);
			}
		}

		GraphicsDevice& device = test::EnsureNullDevice();
		float groundEndX = 10000.0f;
		OctreeScene scene;
		Foliage foliage;
		Camera* camera;
	};
}

// Walking over a page border made all the grass vanish and grow back from the camera outwards: the new
// page brought a grass layer of its own, and adding a layer threw away the chunks of every other one.
TEST_CASE("Grass stays when a streamed page adds another layer", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.UpdateUntilComplete();

	const size_t meadowInstances = grass.foliage.GetTotalInstanceCount();
	REQUIRE(meadowInstances > 0);

	grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
	grass.foliage.Update(*grass.camera);
	CHECK(grass.foliage.GetTotalInstanceCount() >= meadowInstances);

	// The new layer grows although the camera stands still
	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetTotalInstanceCount() == 2 * meadowInstances);

	// Leaving the page again takes only its own layer away
	REQUIRE(grass.foliage.RemoveLayer("Flowers"));
	grass.foliage.InvalidateActiveChunks();
	grass.foliage.Update(*grass.camera);
	CHECK(grass.foliage.GetTotalInstanceCount() == meadowInstances);
}

// Chunks which were built before the terrain under them was there have to be filled once it is.
TEST_CASE("Rebuilding the region of a finished page fills its grass and keeps the rest", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.groundEndX = 0.0f;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.UpdateUntilComplete();

	const size_t westInstances = grass.foliage.GetTotalInstanceCount();
	REQUIRE(westInstances > 0);

	grass.groundEndX = 10000.0f;
	grass.foliage.RebuildRegion(AABB(Vector3(0.0f, -100.0f, -500.0f), Vector3(500.0f, 100.0f, 500.0f)));
	grass.foliage.Update(*grass.camera);
	CHECK(grass.foliage.GetTotalInstanceCount() >= westInstances);

	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetTotalInstanceCount() > westInstances);
}

// Walking into new ground created the chunks of every layer there in a single frame, which cost 5 to 20 ms
// every few seconds of walking.
TEST_CASE("Walking into new ground creates its grass over several updates", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
	grass.UpdateUntilComplete();

	const size_t chunks = grass.foliage.GetActiveChunkCount();
	const size_t instances = grass.foliage.GetTotalInstanceCount();
	REQUIRE(chunks > 0);

	// Two chunks further, a part of the old ones stays in reach
	grass.scene.GetRootSceneNode().SetPosition(Vector3(64.0f, 0.0f, 0.0f));
	grass.scene.UpdateSceneGraph();
	grass.foliage.Update(*grass.camera);

	const size_t kept = grass.foliage.GetActiveChunkCount();
	CHECK(kept > 0);
	CHECK(kept < chunks);

	grass.foliage.Update(*grass.camera);
	CHECK(grass.foliage.GetActiveChunkCount() == kept + 1);

	// The camera stands still, and yet everything in reach gets its grass
	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetActiveChunkCount() == chunks);
	CHECK(grass.foliage.GetTotalInstanceCount() == instances);
}

TEST_CASE("Grass that is still to be created goes with its layer", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
	grass.foliage.Update(*grass.camera);

	REQUIRE(grass.foliage.RemoveLayer("Flowers"));
	grass.UpdateUntilComplete();

	StreamedGrass meadow;
	meadow.foliage.AddLayer(MakeGrassLayer("Meadow"));
	meadow.UpdateUntilComplete();
	CHECK(grass.foliage.GetActiveChunkCount() == meadow.foliage.GetActiveChunkCount());
	CHECK(grass.foliage.GetTotalInstanceCount() == meadow.foliage.GetTotalInstanceCount());
}

// Every layer has a chunk everywhere in reach. Around a town 7000 of them were looked at in every pass, nearly all empty.
TEST_CASE("Only ground with grass on it is part of the scene", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.groundEndX = 0.0f;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.UpdateUntilComplete();

	const uint32 west = grass.foliage.GetRootNode()->GetNumChildren();
	REQUIRE(west > 0);
	CHECK(west < grass.foliage.GetActiveChunkCount());

	// Ground that gets its grass later comes in
	grass.groundEndX = 10000.0f;
	grass.foliage.RebuildRegion(AABB(Vector3(-500.0f, -100.0f, -500.0f), Vector3(500.0f, 100.0f, 500.0f)));
	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetRootNode()->GetNumChildren() == grass.foliage.GetActiveChunkCount());

	// And ground that loses it leaves
	grass.groundEndX = 0.0f;
	grass.foliage.RebuildRegion(AABB(Vector3(-500.0f, -100.0f, -500.0f), Vector3(500.0f, 100.0f, 500.0f)));
	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetRootNode()->GetNumChildren() == west);
}

// A page that streams out takes its layers along. All their chunks at once held up that frame.
TEST_CASE("The grass of a removed layer leaves over several updates", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.UpdateUntilComplete();
	const uint32 meadowNodes = grass.foliage.GetRootNode()->GetNumChildren();
	const size_t meadowInstances = grass.foliage.GetTotalInstanceCount();

	grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
	grass.UpdateUntilComplete();
	REQUIRE(grass.foliage.GetRootNode()->GetNumChildren() == 2 * meadowNodes);

	REQUIRE(grass.foliage.RemoveLayer("Flowers"));
	CHECK(grass.foliage.GetRootNode()->GetNumChildren() == 2 * meadowNodes);

	SECTION("Until all of it is gone")
	{
		for (uint32 i = 0; i < meadowNodes; ++i)
		{
			grass.foliage.Update(*grass.camera);
		}
		CHECK(grass.foliage.GetRootNode()->GetNumChildren() == meadowNodes);
	}

	SECTION("The layer comes back before that")
	{
		grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
		for (uint32 i = 0; i < 4 * meadowNodes; ++i)
		{
			grass.foliage.Update(*grass.camera);
		}
		CHECK(grass.foliage.GetRootNode()->GetNumChildren() == 2 * meadowNodes);
		CHECK(grass.foliage.GetTotalInstanceCount() == 2 * meadowInstances);
	}
}

// Letting go of the chunks left behind is as expensive as creating the new ones.
TEST_CASE("Grass left behind is unloaded over several updates", "[foliage_streaming]")
{
	StreamedGrass grass;
	grass.foliage.AddLayer(MakeGrassLayer("Meadow"));
	grass.foliage.AddLayer(MakeGrassLayer("Flowers"));
	grass.UpdateUntilComplete();

	const uint32 loaded = grass.foliage.GetRootNode()->GetNumChildren();
	REQUIRE(loaded == grass.foliage.GetActiveChunkCount());

	// Far away nothing of the old ground stays in reach
	grass.scene.GetRootSceneNode().SetPosition(Vector3(640.0f, 0.0f, 0.0f));
	grass.scene.UpdateSceneGraph();
	grass.foliage.Update(*grass.camera);
	CHECK(grass.foliage.GetRootNode()->GetNumChildren() >= loaded - 1);

	grass.UpdateUntilComplete();
	CHECK(grass.foliage.GetRootNode()->GetNumChildren() == loaded);
}
