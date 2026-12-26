// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"

#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "math/degree.h"
#include "math/sphere.h"
#include "scene_graph/camera.h"
#include "scene_graph/foliage_chunk.h"
#include "scene_graph/foliage_layer.h"
#include "scene_graph/foliage_lod_group.h"
#include "scene_graph/mesh.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/sub_mesh.h"

#include <algorithm>
#include <cmath>

using namespace mmo;

namespace
{
	/// A 40 x 40 grid of small trees around the origin, as one authored chunk.
	std::shared_ptr<FoliageChunk> MakeTreeChunk()
	{
		GraphicsDevice& device = test::EnsureNullDevice();

		auto mesh = std::make_shared<Mesh>("ChunkCullingTree");
		mesh->SetBounds(AABB(Vector3(-0.5f, 0.0f, -0.5f), Vector3(0.5f, 2.0f, 0.5f)));
		SubMesh& subMesh = mesh->CreateSubMesh();
		subMesh.SetMaterial(std::make_shared<Material>("ChunkCullingBark"));
		subMesh.useSharedVertices = false;
		subMesh.vertexData = std::make_unique<VertexData>(&device);
		subMesh.vertexData->vertexCount = 3;
		subMesh.indexData = std::make_unique<IndexData>();
		subMesh.indexData->indexCount = 3;

		auto chunk = std::make_shared<FoliageChunk>(std::make_shared<FoliageLayer>("Trees", mesh), 0, 0, 80.0f);
		for (int x = 0; x < 40; ++x)
		{
			for (int z = 0; z < 40; ++z)
			{
				FoliageInstanceData instance;
				instance.worldMatrix.MakeTransform(Vector3(x * 2.0f - 40.0f, 0.0f, z * 2.0f - 40.0f), Vector3::UnitScale, Quaternion::Identity);
				chunk->AddInstance(instance);
			}
		}
		chunk->BuildBuffers(device);
		return chunk;
	}
}

TEST_CASE("A chunk draws exactly the instances whose bounding sphere touches the frustum", "[foliage_chunk]")
{
	const std::shared_ptr<FoliageChunk> chunk = MakeTreeChunk();
	REQUIRE(chunk->GetInstanceCount() == 1600);

	Camera camera("ChunkCullingCamera");
	camera.SetAspectRatio(1.0f);
	camera.SetNearClipDistance(0.5f);

	const auto drawnInstances = [&chunk, &camera](RenderQueue& queue)
	{
		std::vector<MeshInstanceData> instances;
		chunk->SetCurrentCamera(camera);
		chunk->PopulateRenderQueue(queue);
		chunk->AppendInstances(instances);
		return instances;
	};

	SECTION("cut by some planes only")
	{
		camera.SetFOVy(Radian(Degree(40.0f)));
		camera.SetFarClipDistance(25.0f);

		RenderQueue queue;
		const std::vector<MeshInstanceData> drawn = drawnInstances(queue);

		// The mesh bounds' centre and half diagonal give the bounding sphere of every instance
		const float radius = std::sqrt(0.5f * 0.5f + 1.0f + 0.5f * 0.5f);
		size_t expected = 0;
		for (int x = 0; x < 40; ++x)
		{
			for (int z = 0; z < 40; ++z)
			{
				if (camera.IsVisible(Sphere(Vector3(x * 2.0f - 40.0f, 1.0f, z * 2.0f - 40.0f), radius)))
				{
					++expected;
				}
			}
		}

		CHECK(expected > 0);
		CHECK(expected < 1600);
		CHECK(drawn.size() == expected);
	}

	SECTION("a later pass that sees everything is not limited by an earlier one")
	{
		camera.SetFOVy(Radian(Degree(40.0f)));
		camera.SetFarClipDistance(25.0f);
		RenderQueue queue;
		CHECK(drawnInstances(queue).size() < 1600);

		FoliageChunk::SetPerInstanceCullingEnabled(false);
		CHECK(drawnInstances(queue).size() == 1600);
		FoliageChunk::SetPerInstanceCullingEnabled(true);
	}

	SECTION("a chunk of one level draws the visible instances of its level")
	{
		auto group = std::make_shared<FoliageLodGroup>(chunk->GetInstanceSpheres(), uint8{ 2 });
		group->Update({ Vector3(0.0f, 0.0f, 12.0f) }, 1.0f, 0.0f);
		REQUIRE(!group->GetInstances(0).empty());
		REQUIRE(!group->GetInstances(1).empty());

		camera.SetFOVy(Radian(Degree(40.0f)));
		camera.SetFarClipDistance(25.0f);
		RenderQueue queue;
		const size_t visible = drawnInstances(queue).size();

		chunk->SetLodGroup(group, 0);
		const size_t fine = drawnInstances(queue).size();
		chunk->SetLodGroup(group, 1);
		const size_t coarse = drawnInstances(queue).size();
		CHECK(fine > 0);
		CHECK(coarse > 0);
		CHECK(fine + coarse == visible);

		// The coarse shadow map of the fog takes the coarsest level for all of them
		camera.SetUsesCoarsestDetail(true);
		CHECK(drawnInstances(queue).size() == visible);
	}

	SECTION("instances in transition are drawn with both levels")
	{
		auto group = std::make_shared<FoliageLodGroup>(chunk->GetInstanceSpheres(), uint8{ 2 });
		group->Update({ Vector3(0.0f, 0.0f, 12.0f) }, 1.0f, 0.0f);
		group->Update({ Vector3(0.0f, 0.0f, 20.0f) }, 1.0f, 0.01f);
		group->Update({ Vector3(0.0f, 0.0f, 20.0f) }, 1.0f, FoliageLodGroup::FadeSeconds * 0.25f);
		REQUIRE(group->IsFading());

		FoliageChunk::SetPerInstanceCullingEnabled(false);
		const auto draw = [&](const uint8 level)
		{
			RenderQueue queue;
			chunk->SetLodGroup(group, level);
			return drawnInstances(queue);
		};
		const auto countPartial = [](const std::vector<MeshInstanceData>& instances)
		{
			return std::count_if(instances.begin(), instances.end(), [](const MeshInstanceData& instance) { return instance.color.w != 1.0f; });
		};

		// An opaque trunk is drawn with one of them only, at first with the old one
		CHECK(draw(0).size() + draw(1).size() == 1600);
		CHECK(countPartial(draw(0)) + countPartial(draw(1)) == 0);

		// Leaves are drawn with both, each showing the pixels the other one leaves out
		chunk->GetMaterial()->SetType(MaterialType::Masked);
		const std::vector<MeshInstanceData> fine = draw(0), coarse = draw(1);
		CHECK(fine.size() + coarse.size() > 1600);
		CHECK(countPartial(fine) == static_cast<int64>(fine.size() + coarse.size()) - 1600);
		CHECK(countPartial(coarse) == countPartial(fine));

		// The shadow map of the fog shows its level in full
		camera.SetUsesCoarsestDetail(true);
		CHECK(draw(1).size() == 1600);
		CHECK(countPartial(draw(1)) == 0);
		FoliageChunk::SetPerInstanceCullingEnabled(true);
	}

	SECTION("the size of a shadow caster is that of a plant, not of the cell")
	{
		CHECK(chunk->GetShadowCasterRadius() == Approx(1.0f));
	}

	SECTION("a plant whose material casts no shadow casts none")
	{
		const FoliageLayerPtr layer = chunk->GetLayer();
		layer->GetSettings().castShadows = true;
		const FoliageChunk caster(layer, 0, 0, 80.0f);
		CHECK(caster.IsCastingShadows());
		CHECK(caster.GetCastsShadows());

		chunk->GetMaterial()->SetCastShadows(false);
		const FoliageChunk other(layer, 0, 0, 80.0f);
		CHECK_FALSE(other.IsCastingShadows());
		CHECK_FALSE(other.GetCastsShadows());
	}

	SECTION("authored chunks of one mesh share their geometry")
	{
		CHECK(chunk->GetInstancingGeometry() == &chunk->GetLayer()->GetMesh()->GetSubMesh(uint16{ 0 }));
	}
}

TEST_CASE("The shares of two levels lie outside of real alpha values", "[foliage_chunk]")
{
	CHECK(instance_coverage::Pack(1.0f) == 1.0f);
	CHECK(instance_coverage::Pack(0.0f) == 2.0f);
	CHECK(instance_coverage::Pack(0.25f) == 2.25f);
	CHECK(instance_coverage::Pack(-0.75f) == -1.75f);
	CHECK(instance_coverage::Pack(-1.0f) == -2.0f);
}
