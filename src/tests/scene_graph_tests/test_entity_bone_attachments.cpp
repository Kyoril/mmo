// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "math/aabb.h"
#include "null_device.h"
#include "scene_graph/bone.h"
#include "scene_graph/entity.h"
#include "scene_graph/mesh.h"
#include "scene_graph/movable_object.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/tag_point.h"

#include <memory>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	/// Something to hang off a bone, like a weapon or a spell effect.
	class AttachedObject final : public MovableObject
	{
	public:
		explicit AttachedObject(const String& name)
			: MovableObject(name)
		{
		}

		// ~ Begin MovableObject
		[[nodiscard]] const String& GetMovableType() const override { return m_type; }
		[[nodiscard]] const AABB& GetBoundingBox() const override { return m_bounds; }
		[[nodiscard]] float GetBoundingRadius() const override { return m_bounds.GetExtents().GetLength(); }
		void VisitRenderables(Renderable::Visitor&, bool) override {}
		void PopulateRenderQueue(RenderQueue&) override {}
		// ~ End MovableObject

	private:
		AABB m_bounds { Vector3(-1.0f, -1.0f, -1.0f), Vector3(1.0f, 1.0f, 1.0f) };
		String m_type { "AttachedObject" };
	};

	/// A mesh whose skeleton consists of a single bone with the given name.
	MeshPtr MeshWithBone(const String& name, const String& boneName)
	{
		auto skeleton = std::make_shared<Skeleton>(name + ".skel");
		skeleton->CreateBone(boneName);
		skeleton->SetBindingPose();

		const auto mesh = std::make_shared<Mesh>(name);
		mesh->CreateSubMesh();
		mesh->SetSkeleton(skeleton);
		return mesh;
	}
}

// A player with a staff on the back who was morphed into a boar crashed the client: the staff kept
// pointing at a tag point of the human skeleton, which the mesh change had freed.
TEST_CASE("Changing an entity's mesh detaches the objects on its bones", "[entity]")
{
	EnsureNullDevice();

	// Declared before the entity, so it outlives it.
	AttachedObject weapon("Weapon");
	Entity entity("Unit", MeshWithBone("test/bone_attachments/Human.hmsh", "back"));
	entity.AttachObjectToBone("back", weapon);
	REQUIRE(weapon.IsAttached());

	SECTION("to a mesh without that bone")
	{
		entity.SetMesh(MeshWithBone("test/bone_attachments/Boar.hmsh", "tail"));
	}

	SECTION("to a mesh with the same bone")
	{
		entity.SetMesh(MeshWithBone("test/bone_attachments/OtherHuman.hmsh", "back"));
	}

	SECTION("to a mesh without a skeleton")
	{
		const auto mesh = std::make_shared<Mesh>("test/bone_attachments/Rock.hmsh");
		mesh->CreateSubMesh();
		entity.SetMesh(mesh);
	}

	REQUIRE_FALSE(weapon.IsAttached());
	CHECK(weapon.GetParentNode() == nullptr);

	// The entity has let go of it as well.
	CHECK(entity.DetachObjectFromBone("Weapon") == nullptr);
}

TEST_CASE("An object can go back on a bone after the entity's mesh changed", "[entity]")
{
	EnsureNullDevice();

	AttachedObject weapon("Weapon");
	Entity entity("Unit", MeshWithBone("test/bone_attachments/Human.hmsh", "back"));
	entity.AttachObjectToBone("back", weapon);

	entity.SetMesh(MeshWithBone("test/bone_attachments/OtherHuman.hmsh", "back"));
	REQUIRE_FALSE(weapon.IsAttached());

	const TagPoint* tagPoint = entity.AttachObjectToBone("back", weapon);
	CHECK(weapon.GetParentNode() == tagPoint);
	CHECK(entity.DetachObjectFromBone("Weapon") == &weapon);
}

// A figure is a dozen parts, each with a draw of its own in every pass, and hides too few pixels to win
// back the pre-pass draws.
TEST_CASE("Only entities without a skeleton take part in the depth pre-pass", "[entity]")
{
	EnsureNullDevice();

	const auto wall = std::make_shared<Mesh>("test/depth_prepass/Wall.hmsh");
	wall->CreateSubMesh();
	const Entity prop("Prop", wall);
	const Entity figure("Figure", MeshWithBone("test/depth_prepass/Human.hmsh", "back"));

	CHECK_FALSE(prop.GetSubEntity(0)->IsExcludedFromDepthPrepass());
	CHECK(figure.GetSubEntity(0)->IsExcludedFromDepthPrepass());
}
