// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The rules that dress characters and creatures, shared by the client and the editor.

#include "catch.hpp"

#include "null_device.h"

#include "character_outfit/entity_customization.h"
#include "character_outfit/outfit_applier.h"
#include "scene_graph/bone.h"
#include "scene_graph/entity.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/scene.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/sub_entity.h"
#include "scene_graph/sub_mesh.h"
#include "scene_graph/tag_point.h"
#include "shared/client_data/proto_client/item_display.pb.h"

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	const String SwordMesh = "test/character_outfit/Sword.hmsh";
	const String ShirtMaterial = "test/character_outfit/Shirt.hmat";

	/// A body with hair, a hidden hood and legs, and bones for a sword.
	struct DressedBody
	{
		Scene scene;
		Entity* entity{ nullptr };
		ItemDisplayAttachmentMap attachments;

		DressedBody()
		{
			auto skeleton = std::make_shared<Skeleton>("test/character_outfit/Body.skel");
			Bone* root = skeleton->CreateBone("Root", 0);
			root->AddChild(*skeleton->CreateBone("hand_r", 1));
			root->AddChild(*skeleton->CreateBone("Hip_L", 2));
			skeleton->SetBindingPose();

			auto mesh = std::make_shared<Mesh>("test/character_outfit/Body.hmsh");
			mesh->SetSkeleton(skeleton);
			mesh->CreateSubMesh("Hair").AddTag("hair");
			SubMesh& longHair = mesh->CreateSubMesh("LongHair");
			longHair.AddTag("hair");
			longHair.SetVisibleByDefault(false);
			mesh->CreateSubMesh("Hood").SetVisibleByDefault(false);
			mesh->CreateSubMesh("Legs").AddTag("legs");

			entity = scene.CreateEntity("Body", mesh);
			entity->ResetSubEntities();
			MeshManager::Get().CreateManual(SwordMesh);
			MaterialManager::Get().CreateManual(ShirtMaterial);
		}

		~DressedBody()
		{
			ClearItemDisplayAttachments(scene, *entity, attachments);
			scene.DestroyEntity(*entity);
		}

		bool Visible(const char* name) const
		{
			return entity->GetSubEntity(name)->IsVisible();
		}

		void Apply(const proto_client::ItemDisplayEntry& entry, const bool drawn = false, const uint32 modelId = 5)
		{
			ApplyOutfitDisplay(scene, *entity, modelId, entry.id(), ToOutfitDisplay(entry), drawn, item_hand::Main,
				[](const uint32 id) { return String(id == 5 || id == 6 ? "Body.hmsh" : "Other.hmsh"); }, attachments);
		}

		String SwordBone()
		{
			REQUIRE(attachments.size() == 1);
			REQUIRE(attachments.begin()->second.attachment);
			return attachments.begin()->second.attachment->GetParent()->GetName();
		}
	};

	proto_client::ItemDisplayEntry MakeSword()
	{
		proto_client::ItemDisplayEntry entry;
		entry.set_id(7);
		entry.set_name("Sword");
		auto* variant = entry.add_variants();
		variant->set_model(0);
		variant->set_mesh(SwordMesh);
		variant->mutable_attached_bone_drawn()->set_bone_name("hand_r");
		variant->mutable_attached_bone_sheath()->set_bone_name("Hip_L");
		return entry;
	}
}

TEST_CASE("An outfit hides, shows and paints parts of the body", "[character_outfit]")
{
	EnsureNullDevice();
	DressedBody body;

	proto_client::ItemDisplayEntry entry;
	entry.set_id(1);
	entry.set_name("Clothes");
	auto* variant = entry.add_variants();
	variant->set_model(6);
	variant->add_hidden_by_tag("hair");
	variant->add_hidden_by_name("Legs");
	variant->add_shown_by_name("Hood");
	(*variant->mutable_material_overrides())["Hood"] = ShirtMaterial;

	SECTION("on a model with the same mesh as the one it is made for")
	{
		body.Apply(entry);
		CHECK_FALSE(body.Visible("Hair"));
		CHECK_FALSE(body.Visible("Legs"));
		CHECK(body.Visible("Hood"));
		CHECK(body.entity->GetSubEntity("Hood")->GetMaterial() == MaterialManager::Get().Load(ShirtMaterial));
	}

	SECTION("not on a model with another mesh")
	{
		variant->set_model(9);
		body.Apply(entry);
		CHECK(body.Visible("Hair"));
		CHECK(body.Visible("Legs"));
		CHECK_FALSE(body.Visible("Hood"));
	}

	SECTION("what is hidden by tag can be shown by name")
	{
		variant->add_shown_by_name("LongHair");
		body.Apply(entry);
		CHECK_FALSE(body.Visible("Hair"));
		CHECK(body.Visible("LongHair"));
	}
}

TEST_CASE("A sword hangs at the hip until it is drawn", "[character_outfit]")
{
	EnsureNullDevice();
	DressedBody body;

	body.Apply(MakeSword());
	CHECK(body.SwordBone() == "Hip_L");

	// The display it came from is gone by now.
	RefreshItemDisplayAttachmentBones(*body.entity, body.attachments, true);
	CHECK(body.SwordBone() == "hand_r");

	// The same item in the same hand is not attached twice.
	body.Apply(MakeSword(), true);
	CHECK(body.attachments.size() == 1);

	ClearItemDisplayAttachments(body.scene, *body.entity, body.attachments);
	CHECK(body.attachments.empty());
	body.Apply(MakeSword(), true);
	CHECK(body.SwordBone() == "hand_r");
}

TEST_CASE("Customization shows the chosen part of a group", "[character_outfit]")
{
	EnsureNullDevice();
	DressedBody body;

	VisibilitySetPropertyGroup hair(1, "Hair");
	hair.subEntityTag = "hair";
	hair.possibleValues.push_back({ 10, "Short", { "Hair" } });
	hair.possibleValues.push_back({ 11, "Long", { "LongHair" } });
	AvatarConfiguration configuration;

	SECTION("the first one without a choice")
	{
		EntityCustomization(*body.entity).Apply(hair, configuration);
		CHECK(body.Visible("Hair"));
		CHECK_FALSE(body.Visible("LongHair"));
	}

	SECTION("the chosen one")
	{
		configuration.chosenOptionPerGroup[1] = 11;
		EntityCustomization(*body.entity).Apply(hair, configuration);
		CHECK_FALSE(body.Visible("Hair"));
		CHECK(body.Visible("LongHair"));
		CHECK(body.Visible("Legs"));
	}

	SECTION("materials only by choice")
	{
		MaterialOverridePropertyGroup skin(2, "Skin");
		skin.possibleValues.push_back({ 20, "Pale", { { "Legs", ShirtMaterial } } });
		const auto before = body.entity->GetSubEntity("Legs")->GetMaterial();
		EntityCustomization(*body.entity).Apply(skin, configuration);
		CHECK(body.entity->GetSubEntity("Legs")->GetMaterial() == before);
		configuration.chosenOptionPerGroup[2] = 20;
		EntityCustomization(*body.entity).Apply(skin, configuration);
		CHECK(body.entity->GetSubEntity("Legs")->GetMaterial() == MaterialManager::Get().Load(ShirtMaterial));
	}
}
