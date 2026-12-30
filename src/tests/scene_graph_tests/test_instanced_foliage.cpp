// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "graphics/graphics_device.h"
#include "null_device.h"
#include "scene_graph/instanced_foliage.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"

#include <memory>

using namespace mmo;
using mmo::test::EnsureNullDevice;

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
