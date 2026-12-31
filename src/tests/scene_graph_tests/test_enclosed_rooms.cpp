// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"
#include "scene_graph/camera.h"
#include "scene_graph/light.h"
#include "scene_graph/movable_object.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_instance.h"
#include "scene_graph/world_model_manager.h"

#include <memory>
#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	/// Stands for anything that is no world model (terrain, a tree, a creature) and counts how often it is drawn.
	class CountedBox final : public MovableObject
	{
	public:
		explicit CountedBox(const String& name)
			: MovableObject(name)
			, m_bounds(Vector3(-1.0f, -1.0f, -1.0f), Vector3(1.0f, 1.0f, 1.0f))
		{
		}

		// ~ Begin MovableObject
		[[nodiscard]] const String& GetMovableType() const override { return m_type; }
		[[nodiscard]] const AABB& GetBoundingBox() const override { return m_bounds; }
		[[nodiscard]] float GetBoundingRadius() const override { return m_bounds.GetExtents().GetLength(); }
		void VisitRenderables(Renderable::Visitor&, bool) override {}
		void PopulateRenderQueue(RenderQueue&) override { ++drawn; }
		// ~ End MovableObject

		int32 drawn { 0 };

	private:
		AABB m_bounds;
		String m_type { "CountedBox" };
	};

	/// A scene with a doorless cellar around the origin, and one box and one lamp in it and beyond its wall each.
	/// The camera stands in the cellar and looks along negative Z, at all of them.
	struct CellarFixture
	{
		const String path = "test/enclosed/Cellar.hwmo";
		WorldModelPtr model;
		std::unique_ptr<OctreeScene> scene;
		std::unique_ptr<WorldModelInstance> cellar;
		CountedBox boxInside { "Inside" };
		CountedBox boxBeyond { "Beyond" };
		SceneNode* cameraNode { nullptr };
		Camera* camera { nullptr };

		explicit CellarFixture(const uint32 roomFlags)
		{
			EnsureNullDevice();

			model = WorldModelManager::Get().CreateManual(path);
			WorldModelGroup& room = model->AddGroup();
			room.SetFlags(roomFlags);
			const AABB box(Vector3(-10.0f, 0.0f, -10.0f), Vector3(10.0f, 4.0f, 10.0f));
			room.SetBoundingBox(box);
			room.AddContainmentVolume(ContainmentVolume::FromAABB(box));

			scene = std::make_unique<OctreeScene>();
			SceneNode& root = scene->GetRootSceneNode();
			cellar = std::make_unique<WorldModelInstance>("Cellar", model);
			root.CreateChildSceneNode("CellarNode")->AttachObject(*cellar);
			root.CreateChildSceneNode("InsideNode", Vector3(0.0f, 2.0f, -6.0f))->AttachObject(boxInside);
			root.CreateChildSceneNode("BeyondNode", Vector3(0.0f, 2.0f, -60.0f))->AttachObject(boxBeyond);

			AddLamp("LampInside", Vector3(0.0f, 2.0f, -6.0f));
			AddLamp("LampBeyond", Vector3(0.0f, 2.0f, -60.0f));

			camera = scene->CreateCamera("Eye");
			cameraNode = root.CreateChildSceneNode("EyeNode", Vector3(0.0f, 2.0f, 5.0f));
			cameraNode->AttachObject(*camera);
			scene->GetRootSceneNode().Update(true, false);
		}

		~CellarFixture()
		{
			cellar->Destroy(*scene);
			cellar.reset();
			scene.reset();
			WorldModelManager::Get().Remove(path);
		}

		void AddLamp(const String& name, const Vector3& position)
		{
			Light& lamp = scene->CreateLight(name, LightType::Point);
			lamp.SetRange(5.0f);
			scene->GetRootSceneNode().CreateChildSceneNode(name + "Node", position)->AttachObject(lamp);
		}

		void Draw()
		{
			boxInside.drawn = 0;
			boxBeyond.drawn = 0;
			scene->QueueVisibleObjects(*camera, false);
		}
	};
}

TEST_CASE("From an enclosed room the scene draws and lights nothing beyond its walls", "[enclosed_rooms]")
{
	CellarFixture fixture(WorldModelGroupFlags::Interior | WorldModelGroupFlags::Enclosed);
	fixture.Draw();

	CHECK(fixture.boxInside.drawn == 1);
	CHECK(fixture.boxBeyond.drawn == 0);

	const auto lamps = fixture.scene->GatherVisibleLights(*fixture.camera);
	REQUIRE(lamps.size() == 1);
	CHECK(lamps[0].position.z == Approx(-6.0f));

	// Back in the open, everything is there again
	fixture.cameraNode->SetPosition(Vector3(0.0f, 2.0f, 50.0f));
	fixture.Draw();
	CHECK(fixture.boxInside.drawn == 1);
	CHECK(fixture.boxBeyond.drawn == 1);
	CHECK(fixture.scene->GetEnclosedView(*fixture.camera) == nullptr);
	CHECK(fixture.scene->GatherVisibleLights(*fixture.camera).size() == 2);
}

TEST_CASE("A room that is not marked enclosed keeps the world in the picture", "[enclosed_rooms]")
{
	CellarFixture fixture(WorldModelGroupFlags::Interior);
	fixture.Draw();

	CHECK(fixture.boxInside.drawn == 1);
	CHECK(fixture.boxBeyond.drawn == 1);
	CHECK(fixture.scene->GatherVisibleLights(*fixture.camera).size() == 2);
}
