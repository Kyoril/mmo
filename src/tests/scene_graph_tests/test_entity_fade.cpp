// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/typedefs.h"

#include "graphics/material.h"
#include "scene_graph/entity.h"
#include "scene_graph/mesh.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/sub_entity.h"
#include "scene_graph/sub_mesh.h"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	/// The queue groups an entity puts its parts into.
	std::vector<uint8> GetGroups(Entity& entity, const bool forShadows = false)
	{
		std::vector<uint8> groups;
		RenderQueue queue;
		queue.SetQueueingShadowCasters(forShadows);
		const scoped_connection connection{ queue.renderableQueued.connect(
			[&groups](Renderable&, const uint8 groupId, uint16, RenderQueue&)
			{
				groups.push_back(groupId);
				return true;
			}) };
		entity.PopulateRenderQueue(queue);
		return groups;
	}
}

TEST_CASE("An entity that fades is drawn after the opaque geometry", "[entity_fade]")
{
	const auto mesh = std::make_shared<Mesh>("Fading");
	mesh->CreateSubMesh();
	Entity entity("Fading", mesh);
	REQUIRE(entity.GetNumSubEntities() == 1);
	const SubEntity& part = *entity.GetSubEntity(0);

	CHECK(GetGroups(entity) == std::vector<uint8>{ Main });
	CHECK_FALSE(part.IsExcludedFromDepthPrepass());
	CHECK(entity.IsCastingShadows());

	entity.SetOpacity(0.6f);
	CHECK(GetGroups(entity) == std::vector<uint8>{ Fading });
	CHECK(Fading > TerrainGeometry);
	CHECK(Fading < Transparent);
	CHECK(part.GetOpacity() == 0.6f);
	CHECK(part.IsExcludedFromDepthPrepass());
	CHECK(entity.IsCastingShadows());

	entity.SetOpacity(0.4f);
	CHECK_FALSE(entity.IsCastingShadows());

	entity.SetOpacity(0.0f);
	CHECK(GetGroups(entity).empty());

	entity.SetOpacity(1.0f);
	CHECK(GetGroups(entity) == std::vector<uint8>{ Main });
	CHECK(entity.IsCastingShadows());
}

TEST_CASE("An entity that fades is not merged with others of its kind", "[entity_fade]")
{
	const auto mesh = std::make_shared<Mesh>("Merged");
	SubMesh& subMesh = mesh->CreateSubMesh();
	subMesh.indexData = std::make_unique<IndexData>();
	subMesh.SetMaterial(std::make_shared<Material>("Merged"));
	Entity entity("Merged", mesh);
	const SubEntity& part = *entity.GetSubEntity(0);
	REQUIRE(part.GetInstancingGeometry() == &subMesh);

	// Merged draws know no opacity: the entity would be drawn solid.
	entity.SetOpacity(0.6f);
	CHECK(part.GetInstancingGeometry() == nullptr);

	entity.SetOpacity(1.0f);
	CHECK(part.GetInstancingGeometry() == &subMesh);
}

TEST_CASE("An entity the camera is too close to disappears but keeps its shadow", "[entity_fade]")
{
	const auto mesh = std::make_shared<Mesh>("Close");
	mesh->CreateSubMesh();
	Entity entity("Close", mesh);
	const SubEntity& part = *entity.GetSubEntity(0);

	entity.SetCameraOpacity(0.5f);
	CHECK(GetGroups(entity) == std::vector<uint8>{ Fading });
	CHECK(GetGroups(entity, true) == std::vector<uint8>{ Main });
	CHECK(part.GetOpacity() == 0.5f);
	CHECK(part.IsExcludedFromDepthPrepass());

	// Both reasons to fade add up
	entity.SetOpacity(0.5f);
	CHECK(part.GetOpacity() == 0.25f);
	entity.SetOpacity(1.0f);

	entity.SetCameraOpacity(0.0f);
	CHECK(GetGroups(entity).empty());
	CHECK(GetGroups(entity, true) == std::vector<uint8>{ Main });
	CHECK(entity.IsCastingShadows());

	entity.SetCameraOpacity(1.0f);
	CHECK(GetGroups(entity) == std::vector<uint8>{ Main });
}
