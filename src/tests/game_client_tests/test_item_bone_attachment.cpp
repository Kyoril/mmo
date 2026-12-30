// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Item displays describe weapons for the main hand only; off hand weapons are mirrored.

#include "catch.hpp"

#include "game/item.h"
#include "character_outfit/outfit_display.h"
#include "shared/client_data/proto_client/item_display.pb.h"

using namespace mmo;

namespace
{
	void SetBone(proto_client::ItemDisplayBoneAttachment& bone, const char* name, const Vector3& offset, const Quaternion& rotation)
	{
		bone.set_bone_name(name);
		bone.set_offset_x(offset.x);
		bone.set_offset_y(offset.y);
		bone.set_offset_z(offset.z);
		bone.set_rotation_w(rotation.w);
		bone.set_rotation_x(rotation.x);
		bone.set_rotation_y(rotation.y);
		bone.set_rotation_z(rotation.z);
		bone.set_scale_x(0.75f);
		bone.set_scale_y(0.75f);
		bone.set_scale_z(0.75f);
	}

	OutfitVariant MakeWeapon(const char* drawnBone, const char* sheathBone)
	{
		proto_client::ItemDisplayVariant variant;
		variant.set_model(0);
		SetBone(*variant.mutable_attached_bone_drawn(), drawnBone, Vector3(-0.1f, -0.05f, 0.02f), Quaternion(0.704f, 0.062f, -0.062f, -0.704f));
		SetBone(*variant.mutable_attached_bone_sheath(), sheathBone, Vector3(-0.045f, 0.01f, 0.02f), Quaternion::Identity);
		return ToOutfitVariant(variant);
	}

	void CheckVector(const Vector3& actual, const Vector3& expected)
	{
		CHECK(actual.x == Approx(expected.x).margin(0.005));
		CHECK(actual.y == Approx(expected.y).margin(0.005));
		CHECK(actual.z == Approx(expected.z).margin(0.005));
	}

	Vector3 MirrorX(const Vector3& v)
	{
		return Vector3(-v.x, v.y, v.z);
	}
}

TEST_CASE("chest armor covers only the shirt and removing it reveals the shirt", "[item_display]")
{
	for (uint32 slot = 0; slot < player_equipment_slots::Count_; ++slot)
	{
		CHECK(ShouldShowEquipmentSlot(slot, true) == (slot != player_equipment_slots::Body));
		CHECK(ShouldShowEquipmentSlot(slot, false));
	}
}

TEST_CASE("only the off hand slot is the off hand", "[item_display]")
{
	CHECK(GetItemHandForSlot(player_equipment_slots::Offhand) == item_hand::Off);
	CHECK(GetItemHandForSlot(player_equipment_slots::Mainhand) == item_hand::Main);
	CHECK(GetItemHandForSlot(player_equipment_slots::Chest) == item_hand::Main);
}

TEST_CASE("main hand weapons use the authored attachment", "[item_display]")
{
	const auto variant = MakeWeapon("hand_r", "Hip_L");

	const auto drawn = ResolveItemBoneAttachment(variant, true, item_hand::Main);
	REQUIRE(drawn.has_value());
	CHECK(drawn->bone == "hand_r");
	CheckVector(drawn->offset, Vector3(-0.1f, -0.05f, 0.02f));
	CHECK((drawn->rotation == Quaternion(0.704f, 0.062f, -0.062f, -0.704f)));
	CHECK(drawn->scale.x == Approx(0.75f));

	const auto sheathed = ResolveItemBoneAttachment(variant, false, item_hand::Main);
	REQUIRE(sheathed.has_value());
	CHECK(sheathed->bone == "Hip_L");
}

TEST_CASE("off hand weapons are drawn in the left hand", "[item_display]")
{
	const auto hand = ResolveItemBoneAttachment(MakeWeapon("hand_r", "Hip_L"), true, item_hand::Off);
	REQUIRE(hand.has_value());
	CHECK(hand->bone == "hand_l");
	CHECK(hand->scale.x == Approx(0.75f));

	const auto socket = ResolveItemBoneAttachment(MakeWeapon("Weapon_R", "Hip_L"), true, item_hand::Off);
	REQUIRE(socket.has_value());
	CHECK(socket->bone == "Weapon_L");
	CheckVector(socket->offset, Vector3(0.1f, -0.05f, 0.02f));
}

TEST_CASE("off hand weapons are sheathed on the other hip", "[item_display]")
{
	const auto attachment = ResolveItemBoneAttachment(MakeWeapon("Weapon_R", "Hip_L"), false, item_hand::Off);
	REQUIRE(attachment.has_value());
	CHECK(attachment->bone == "Hip_R");
	CheckVector(attachment->offset, Vector3(0.045f, 0.01f, 0.02f));
	CHECK((attachment->rotation == Quaternion::Identity));

	CHECK(ResolveItemBoneAttachment(MakeWeapon("Weapon_R", "Hip_R"), false, item_hand::Off)->bone == "Hip_L");
}

TEST_CASE("an off hand weapon on the hand bone mirrors the main hand grip", "[item_display]")
{
	const auto variant = MakeWeapon("hand_r", "Hip_L");
	const auto main = ResolveItemBoneAttachment(variant, true, item_hand::Main);
	const auto off = ResolveItemBoneAttachment(variant, true, item_hand::Off);
	REQUIRE(main.has_value());
	REQUIRE(off.has_value());

	// Bind pose axes of hand_r in the human male skeleton. hand_l has the mirrored axes, negated.
	const Vector3 rightX(0.615f, 0.700f, -0.363f);
	const Vector3 rightY(-0.742f, 0.669f, 0.032f);
	const Vector3 rightZ(0.265f, 0.250f, 0.931f);
	const auto toRight = [&](const Vector3& v) { return rightX * v.x + rightY * v.y + rightZ * v.z; };
	const auto toLeft = [&](const Vector3& v) { return MirrorX(toRight(v)) * -1.0f; };

	CheckVector(toLeft(off->offset), MirrorX(toRight(main->offset)));

	// Edge (Y) and blade (Z) point where the mirror image of the main hand weapon points.
	CheckVector(toLeft(off->rotation * Vector3(0.0f, 1.0f, 0.0f)), MirrorX(toRight(main->rotation * Vector3(0.0f, 1.0f, 0.0f))));
	CheckVector(toLeft(off->rotation * Vector3(0.0f, 0.0f, 1.0f)), MirrorX(toRight(main->rotation * Vector3(0.0f, 0.0f, 1.0f))));
}

TEST_CASE("shields and back attachments stay where they are in the off hand", "[item_display]")
{
	const auto variant = MakeWeapon("Weapon_Shield", "Back_M");

	const auto drawn = ResolveItemBoneAttachment(variant, true, item_hand::Off);
	REQUIRE(drawn.has_value());
	CHECK(drawn->bone == "Weapon_Shield");
	CheckVector(drawn->offset, Vector3(-0.1f, -0.05f, 0.02f));
	CHECK((drawn->rotation == Quaternion(0.704f, 0.062f, -0.062f, -0.704f)));

	CHECK(ResolveItemBoneAttachment(variant, false, item_hand::Off)->bone == "Back_M");
}

TEST_CASE("missing attachments fall back to the ones defined", "[item_display]")
{
	proto_client::ItemDisplayVariant variant;
	variant.set_model(0);
	CHECK_FALSE(ResolveItemBoneAttachment(ToOutfitVariant(variant), true, item_hand::Off).has_value());

	SetBone(*variant.mutable_attached_bone_default(), "Weapon_R", Vector3::Zero, Quaternion::Identity);
	CHECK(ResolveItemBoneAttachment(ToOutfitVariant(variant), false, item_hand::Main)->bone == "Weapon_R");
	CHECK(ResolveItemBoneAttachment(ToOutfitVariant(variant), true, item_hand::Off)->bone == "Weapon_L");
}
