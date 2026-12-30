// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The editor reads item displays with its own schema. It has to get the same outfit out of them as the client,
// see test_character_outfit.cpp in scene_graph_tests for that side.

#include "catch.hpp"

#include "character_outfit/outfit_display.h"
#include "shared/proto_data/item_display.pb.h"

using namespace mmo;

TEST_CASE("The editor's item displays become the same outfit", "[outfit_display]")
{
	proto::ItemDisplayEntry entry;
	entry.set_id(7);
	entry.set_name("Sword");
	auto* first = entry.add_variants();
	first->set_model(3);
	first->add_hidden_by_name("Hair");
	first->add_hidden_by_tag("legs");
	first->add_shown_by_name("Hood");
	first->add_shown_by_tag("robe");
	(*first->mutable_material_overrides())["Chest"] = "Chest.hmi";
	auto* layer = first->add_material_layers();
	layer->set_sub_entity("Legs");
	layer->set_layer("Pants");
	layer->set_material("Pants.hmi");
	auto* second = entry.add_variants();
	second->set_model(0);
	second->set_mesh("Sword.hmsh");
	auto* bone = second->mutable_attached_bone_drawn();
	bone->set_bone_name("hand_r");
	bone->set_offset_y(2.0f);
	bone->set_rotation_w(0.0f);
	bone->set_rotation_z(1.0f);
	bone->set_scale_x(3.0f);

	const OutfitDisplay display = ToOutfitDisplay(entry);
	REQUIRE(display.variants.size() == 2);
	const OutfitVariant& clothes = display.variants[0];
	CHECK(clothes.model == 3);
	CHECK(clothes.hiddenByName == std::vector<String>{ "Hair" });
	CHECK(clothes.hiddenByTag == std::vector<String>{ "legs" });
	CHECK(clothes.shownByName == std::vector<String>{ "Hood" });
	CHECK(clothes.shownByTag == std::vector<String>{ "robe" });
	REQUIRE(clothes.materialOverrides.size() == 1);
	CHECK(clothes.materialOverrides[0] == std::pair<String, String>("Chest", "Chest.hmi"));
	REQUIRE(clothes.materialLayers.size() == 1);
	CHECK(clothes.materialLayers[0].subEntity == "Legs");
	CHECK(clothes.materialLayers[0].layer == "Pants");
	CHECK(clothes.materialLayers[0].material == "Pants.hmi");
	CHECK(clothes.mesh.empty());

	const OutfitVariant& sword = display.variants[1];
	CHECK(sword.mesh == "Sword.hmsh");
	CHECK_FALSE(sword.boneDefault);
	CHECK_FALSE(sword.boneSheath);
	REQUIRE(sword.boneDrawn);
	CHECK(sword.boneDrawn->bone == "hand_r");
	CHECK(sword.boneDrawn->offset == Vector3(0.0f, 2.0f, 0.0f));
	CHECK(sword.boneDrawn->rotation.w == 0.0f);
	CHECK(sword.boneDrawn->rotation.z == 1.0f);
	CHECK(sword.boneDrawn->scale == Vector3(3.0f, 1.0f, 1.0f));
}
