// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/task_system.h"
#include "null_device.h"
#include "scene_graph/camera.h"
#include "scene_graph/movable_object.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	/// Runs the worker pool for as long as it lives.
	struct WorkerPool
	{
		WorkerPool() { TaskSystem::Get().Initialize(4); }
		~WorkerPool() { TaskSystem::Get().Shutdown(); }
	};

	/// A box that notes down when it is queued.
	class QueuedBox final : public MovableObject
	{
	public:
		QueuedBox(const String& name, const float halfSize, std::vector<const MovableObject*>& queued)
			: MovableObject(name)
			, m_bounds(Vector3(-halfSize, -halfSize, -halfSize), Vector3(halfSize, halfSize, halfSize))
			, m_queued(queued)
		{
		}

		// ~ Begin MovableObject
		[[nodiscard]] const String& GetMovableType() const override { return m_type; }
		[[nodiscard]] const AABB& GetBoundingBox() const override { return m_bounds; }
		[[nodiscard]] float GetBoundingRadius() const override { return m_bounds.GetExtents().GetLength(); }
		void VisitRenderables(Renderable::Visitor&, bool) override {}
		void PopulateRenderQueue(RenderQueue&) override { m_queued.push_back(this); }
		// ~ End MovableObject

		/// Changes the box in place, like terrain whose heights are edited.
		void Shrink(const float halfSize)
		{
			m_bounds = AABB(Vector3(-halfSize, -halfSize, -halfSize), Vector3(halfSize, halfSize, halfSize));
			InvalidateWorldBounds();
		}

	private:
		AABB m_bounds;
		std::vector<const MovableObject*>& m_queued;
		String m_type { "QueuedBox" };
	};

	/// A town of boxes around a camera, enough of them that the search is worth several threads: crowded and empty
	/// quarters, nodes with several objects, hidden ones, some without shadow, and things bigger than any octant.
	struct Town
	{
		std::vector<const MovableObject*> queued;
		std::vector<std::unique_ptr<QueuedBox>> boxes;
		std::unique_ptr<OctreeScene> scene;
		Camera* camera { nullptr };
		std::vector<ShadowView> shadowViews;

		Town()
		{
			EnsureNullDevice();
			scene = std::make_unique<OctreeScene>();
			SceneNode& root = scene->GetRootSceneNode();

			std::mt19937 random(7);
			const auto pick = [&random](const float from, const float to)
			{
				return from + (to - from) * static_cast<float>(random() % 10000) / 10000.0f;
			};

			for (int32 i = 0; i < 4000; ++i)
			{
				const float spread = i % 3 == 0 ? 60.0f : 500.0f;
				SceneNode* node = root.CreateChildSceneNode("Node" + std::to_string(i), Vector3(pick(-spread, spread), pick(0.0f, 30.0f), pick(-spread, spread)));
				const int32 objects = i % 11 == 0 ? 3 : 1;
				for (int32 j = 0; j < objects; ++j)
				{
					const float halfSize = i % 500 == 0 ? 20000.0f : (i % 7 == 0 ? 0.1f : pick(0.5f, 6.0f));
					auto box = std::make_unique<QueuedBox>("Box" + std::to_string(i) + "_" + std::to_string(j), halfSize, queued);
					box->SetCastShadows(i % 5 != 0);
					box->SetVisible(i % 13 != 0);
					node->AttachObject(*box);
					boxes.push_back(std::move(box));
				}
			}

			camera = scene->CreateCamera("Eye");
			camera->SetFarClipDistance(400.0f);
			root.CreateChildSceneNode("EyeNode", Vector3(20.0f, 5.0f, 40.0f))->AttachObject(*camera);

			// Three shadow maps of a low sun, each bigger than the one before it
			for (int32 i = 0; i < 3; ++i)
			{
				Camera* sun = scene->CreateCamera("Sun" + std::to_string(i));
				const float size = 40.0f * static_cast<float>(1 << i);
				sun->SetProjectionType(ProjectionType::Orthographic);
				sun->SetOrthoWindow(size, size);
				sun->SetNearClipDistance(0.1f);
				sun->SetFarClipDistance(600.0f);
				SceneNode* node = root.CreateChildSceneNode("SunNode" + std::to_string(i), Vector3(150.0f, 120.0f, 150.0f));
				node->AttachObject(*sun);
				// The null device projects along negative Z
				node->LookAt(Vector3(20.0f, 5.0f, 20.0f), TransformSpace::World, Vector3::NegativeUnitZ);
				shadowViews.push_back(ShadowView{ sun, 0.3f * static_cast<float>(i) });
			}

			root.Update(true, false);
		}

		~Town()
		{
			scene.reset();
		}

		/// What the camera's picture is made of, in the order it is queued.
		const std::vector<const MovableObject*>& Draw()
		{
			queued.clear();
			scene->QueueVisibleObjects(*camera, false);
			return queued;
		}

		std::vector<ShadowCaster> Gather() const
		{
			std::vector<ShadowCaster> casters;
			scene->GatherShadowCasters(shadowViews, casters);
			return casters;
		}
	};

	/// The same objects in another order.
	template <typename T>
	std::vector<T> Sorted(std::vector<T> objects)
	{
		std::sort(objects.begin(), objects.end());
		return objects;
	}
}

// The order counts as much as the objects: equal materials keep it, and blended surfaces at the same distance do.
TEST_CASE("Workers find the visible objects in the order one thread finds them", "[parallel_culling]")
{
	Town town;
	const std::vector<const MovableObject*> serial = town.Draw();

	std::vector<const MovableObject*> expected;
	for (const auto& box : town.boxes)
	{
		if (box->ShouldBeVisible() && town.camera->IsVisible(box->GetWorldBoundingBox(true)))
		{
			expected.push_back(box.get());
		}
	}
	REQUIRE(expected.size() > 200);
	REQUIRE(expected.size() < town.boxes.size() / 2);
	CHECK(Sorted(serial) == Sorted(expected));

	const WorkerPool workers;
	for (int32 i = 0; i < 20; ++i)
	{
		REQUIRE(town.Draw() == serial);
	}
}

TEST_CASE("Workers find the casters of each shadow map in the order one thread finds them", "[parallel_culling]")
{
	Town town;
	const std::vector<ShadowCaster> serial = town.Gather();

	// A box can touch all planes of a map and still be beside it, where the planes meet
	AABB region;
	region.SetNull();
	for (const ShadowView& view : town.shadowViews)
	{
		for (int32 corner = 0; corner < 8; ++corner)
		{
			region.Combine(view.camera->GetWorldSpaceCorners()[corner]);
		}
	}

	for (size_t view = 0; view < town.shadowViews.size(); ++view)
	{
		std::vector<const MovableObject*> found;
		for (const ShadowCaster& caster : serial)
		{
			if (caster.IsIn(view))
			{
				found.push_back(caster.object);
			}
		}

		std::vector<const MovableObject*> expected;
		for (const auto& box : town.boxes)
		{
			if (box->ShouldBeVisible() && box->IsCastingShadows() && region.Intersects(box->GetWorldBoundingBox(true))
				&& town.shadowViews[view].camera->IsVisible(box->GetWorldBoundingBox(true))
				&& box->GetShadowCasterRadius() >= town.shadowViews[view].minCasterWorldRadius)
			{
				expected.push_back(box.get());
			}
		}
		REQUIRE(expected.size() > 10);
		CHECK(Sorted(found) == Sorted(expected));
	}

	const WorkerPool workers;
	for (int32 i = 0; i < 20; ++i)
	{
		REQUIRE(town.Gather() == serial);
	}
}

// Nobody but the main thread may bring an outdated box up to date: two threads could do it at the same time. Whoever
// shares a node is told apart by its own box.
TEST_CASE("Objects with outdated bounds are judged by their new ones", "[parallel_culling]")
{
	Town town;
	const WorkerPool workers;
	const size_t queuedBefore = town.Draw().size();
	const size_t castersBefore = town.Gather().size();

	std::vector<const MovableObject*> shrunk;
	for (const auto& box : town.boxes)
	{
		if (box->GetParentSceneNode()->GetNumAttachedObjects() > 1)
		{
			box->Shrink(0.5f);
			shrunk.push_back(box.get());
		}
	}
	REQUIRE(shrunk.size() > 1000);

	const std::vector<const MovableObject*> queued = town.Draw();
	const std::vector<ShadowCaster> casters = town.Gather();
	CHECK(queued.size() < queuedBefore);
	CHECK(casters.size() < castersBefore);

	for (const MovableObject* box : shrunk)
	{
		const bool isQueued = std::find(queued.begin(), queued.end(), box) != queued.end();
		REQUIRE(isQueued == (box->ShouldBeVisible() && town.camera->IsVisible(box->GetWorldBoundingBox(true))));

		const auto caster = std::find_if(casters.begin(), casters.end(), [box](const ShadowCaster& found) { return found.object == box; });
		if (caster != casters.end())
		{
			for (size_t view = 0; view < town.shadowViews.size(); ++view)
			{
				REQUIRE((!caster->IsIn(view) || town.shadowViews[view].camera->IsVisible(box->GetWorldBoundingBox(true))));
			}
		}
	}
}
