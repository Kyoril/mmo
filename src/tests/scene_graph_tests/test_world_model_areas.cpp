// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "memory_source.h"
#include "vector_sink.h"
#include "reader.h"
#include "writer.h"

#include "null_device.h"
#include "math/degree.h"
#include "math/quaternion.h"
#include "math/radian.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_instance.h"
#include "scene_graph/world_model_manager.h"
#include "scene_graph/world_model_serializer.h"

#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	void AddArea(WorldModel& model, const uint32 zoneId, const Vector3& min, const Vector3& max)
	{
		WorldModelArea area;
		area.name = "Area " + std::to_string(model.GetAreas().size());
		area.zoneId = zoneId;
		area.volumes.push_back(ContainmentVolume::FromAABB(AABB(min, max), "Volume"));
		model.GetAreas().push_back(area);
	}

	std::vector<char> Save(const WorldModel& model)
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		WorldModelSerializer serializer;
		serializer.Serialize(model, writer, world_model_version::Latest);
		return buffer;
	}

	uint32 ZoneAt(const WorldModelInstance& instance, const Vector3& point)
	{
		WorldModelZoneHit hit;
		instance.FindZone(point, hit);
		return hit.zoneId;
	}
}

TEST_CASE("Areas survive a save and load", "[world_model_areas]")
{
	WorldModel source;
	source.AddGroup().AddContainmentVolume(ContainmentVolume::FromAABB(AABB(Vector3::Zero, Vector3(1.0f, 2.0f, 3.0f)), "Room"));
	AddArea(source, 0, Vector3(-1.0f, 0.0f, -2.0f), Vector3(5.0f, 4.0f, 6.0f));
	AddArea(source, 7, Vector3(0.0f, -3.0f, 0.0f), Vector3(2.0f, 0.0f, 2.0f));

	const std::vector<char> buffer = Save(source);
	WorldModel loaded;
	io::MemorySource memory{ buffer.data(), buffer.data() + buffer.size() };
	io::Reader reader{ memory };
	WorldModelDeserializer deserializer{ loaded };
	REQUIRE(deserializer.Read(reader));

	REQUIRE(loaded.GetAreas().size() == 2);
	CHECK(loaded.GetAreas()[0].name == "Area 0");
	CHECK(loaded.GetAreas()[0].zoneId == 0);
	CHECK(loaded.GetAreas()[1].zoneId == 7);
	REQUIRE(loaded.GetAreas()[1].volumes.size() == 1);
	CHECK(loaded.GetAreas()[1].volumes[0].name == "Volume");
	CHECK(loaded.GetAreas()[1].volumes[0].boundingBox.min.y == Approx(-3.0f));
	CHECK(loaded.GetAreas()[1].volumes[0].planes.size() == 6);

	// The volumes of the rooms are written by the same code
	REQUIRE(loaded.GetGroup(0)->GetContainmentVolumes().size() == 1);
	CHECK(loaded.GetGroup(0)->GetContainmentVolumes()[0].name == "Room");
	CHECK(loaded.GetGroup(0)->GetContainmentVolumes()[0].boundingBox.max.z == Approx(3.0f));
}

TEST_CASE("The zone of an area follows the placement of the world model", "[world_model_areas]")
{
	EnsureNullDevice();
	OctreeScene scene;

	const WorldModelPtr model = WorldModelManager::Get().CreateManual("Test/AreaInn.hwmo");
	AddArea(*model, 0, Vector3(0.0f, 0.0f, 0.0f), Vector3(10.0f, 4.0f, 2.0f));
	AddArea(*model, 9, Vector3(0.0f, 0.0f, 0.0f), Vector3(1.0f, 1.0f, 1.0f));

	{
		WorldModelInstance instance("AreaInn", model);
		SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode();
		node->SetPosition(Vector3(100.0f, 0.0f, 0.0f));
		node->SetOrientation(Quaternion(Radian(Degree(180.0f)), Vector3::UnitY));
		node->AttachObject(instance);

		// Turned by half a turn, the building stretches to -x and -z of its origin
		const Vector3 inside(95.0f, 1.0f, -1.0f);
		const Vector3 mirrored(105.0f, 1.0f, 1.0f);

		// Without a zone of the placement the area defines none
		CHECK(ZoneAt(instance, inside) == 0);

		instance.SetPlacementZone(28);
		CHECK(ZoneAt(instance, inside) == 28);
		CHECK(ZoneAt(instance, mirrored) == 0);

		// The smaller of two areas wins, with the zone it names itself
		CHECK(ZoneAt(instance, Vector3(99.5f, 0.5f, -0.5f)) == 9);

		node->DetachObject(instance);
	}

	WorldModelManager::Get().Remove("Test/AreaInn.hwmo");
}

TEST_CASE("Areas of child world models are found and take the zone of the placement", "[world_model_areas]")
{
	EnsureNullDevice();
	OctreeScene scene;

	const WorldModelPtr house = WorldModelManager::Get().CreateManual("Test/AreaHouse.hwmo");
	AddArea(*house, 0, Vector3(-2.0f, 0.0f, -2.0f), Vector3(2.0f, 3.0f, 2.0f));

	const WorldModelPtr town = WorldModelManager::Get().CreateManual("Test/AreaTown.hwmo");
	WorldModelChildRef ref;
	ref.wmoPath = "Test/AreaHouse.hwmo";
	ref.name = "House";
	ref.position = Vector3(50.0f, 0.0f, 0.0f);
	town->AddChildRef(ref);

	{
		WorldModelInstance instance("AreaTown", town);
		instance.SetPlacementZone(5);
		SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode();
		node->AttachObject(instance);

		CHECK(ZoneAt(instance, Vector3(51.0f, 1.0f, 0.0f)) == 5);
		CHECK(ZoneAt(instance, Vector3(1.0f, 1.0f, 0.0f)) == 0);

		// Also when the zone is set on a building that stands already, as the editor does
		instance.SetPlacementZone(6);
		CHECK(ZoneAt(instance, Vector3(51.0f, 1.0f, 0.0f)) == 6);

		node->DetachObject(instance);
	}

	WorldModelManager::Get().Remove("Test/AreaTown.hwmo");
	WorldModelManager::Get().Remove("Test/AreaHouse.hwmo");
}
