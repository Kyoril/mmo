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
