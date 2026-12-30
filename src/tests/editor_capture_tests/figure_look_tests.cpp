// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// What the editor's figure pictures show: which displays a creature or a dressed character wears, and where the
// camera stands so that all of it is in the picture.

#include "catch.hpp"

#include "mmo_edit/figure_look.h"
#include "game/character_customization/customizable_avatar_definition.h"
#include "proto_data/project.h"

#include <cmath>

using namespace mmo;

namespace
{
	constexpr uint32 GuardModel = 5;
	constexpr uint32 HeroModel = 6;

	struct Data
	{
		proto::Project project;
		ClientLooks looks;

		Data()
		{
			AddModel(GuardModel, 0).add_item_displays(101);
			looks.models.getById(GuardModel)->add_item_displays(102);
			(*looks.models.getById(GuardModel)->mutable_customizationproperties())[3] = 9;
			AddModel(HeroModel, model_data_flags::IsCustomizable | model_data_flags::IsPlayerCharacter);

			auto* guard = project.units.add(1);
			guard->set_name("Guard");
			guard->set_malemodel(GuardModel);
			guard->set_scale(1.5f);

			AddItem(10, inventory_type::Chest, 201);
			AddItem(11, inventory_type::Body, 202);
			AddItem(12, inventory_type::Weapon, 203);
			AddItem(13, inventory_type::Shield, 204);
			AddItem(14, inventory_type::NonEquip, 205);
			AddItem(15, inventory_type::Finger, 0);
			for (uint32 id = 201; id <= 205; ++id)
			{
				looks.itemDisplays.add(id)->set_name("Display");
			}
		}

		proto::ModelDataEntry& AddModel(const uint32 id, const uint32 flags)
		{
			auto* model = looks.models.add(id);
			model->set_name("Model");
			model->set_filename("Model.hmsh");
			model->set_flags(flags);
			return *model;
		}

		void AddItem(const uint32 id, const inventory_type::Type type, const uint32 displayId)
		{
			auto* item = project.items.add(id);
			item->set_name("Item");
			item->set_inventorytype(type);
			item->set_displayid(displayId);
		}
	};

	std::vector<uint32> Displays(const FigureLook& look)
	{
		std::vector<uint32> result;
		for (const auto& worn : look.worn)
		{
			result.push_back(worn.displayId);
		}
		return result;
	}
}

TEST_CASE("A creature wears what its model names", "[figure_look]")
{
	Data data;
	String error;
	const auto look = DescribeCreature(data.project, data.looks, 1, error);
	REQUIRE(look);
	CHECK(look->modelId == GuardModel);
	CHECK(look->scale == 1.5f);
	CHECK(Displays(*look) == std::vector<uint32>{ 101, 102 });
	CHECK(look->customization.at(3) == 9);
	CHECK_FALSE(look->completeCustomization);
	CHECK(look->idleAnimation == "Idle");
	CHECK(look->deathAnimation == "Death");

	CHECK_FALSE(DescribeCreature(data.project, data.looks, 2, error));
	CHECK(error == "there is no creature 2");
}

TEST_CASE("A creature stands the way its animation profile says", "[figure_look]")
{
	Data data;
	auto* profile = data.project.animationProfiles.add(4);
	profile->set_name("Wolf");
	auto* binding = profile->mutable_base()->add_bindings();
	binding->set_slot(proto::ANIM_SLOT_IDLE);
	binding->set_clip("WolfIdle");
	auto* death = profile->mutable_base()->add_bindings();
	death->set_slot(proto::ANIM_SLOT_DEATH);
	death->set_clip("WolfDeath");
	data.looks.models.getById(GuardModel)->set_animation_profile(4);

	String error;
	CHECK(DescribeCreature(data.project, data.looks, 1, error)->idleAnimation == "WolfIdle");
	CHECK(DescribeCreature(data.project, data.looks, 1, error)->deathAnimation == "WolfDeath");
}

TEST_CASE("A creature whose model the client does not know has no picture", "[figure_look]")
{
	Data data;
	data.project.units.getById(1)->set_malemodel(77);
	String error;
	CHECK_FALSE(DescribeCreature(data.project, data.looks, 1, error));
	CHECK(error == "there is no model 77");
}

TEST_CASE("A character wears its items in their slots", "[figure_look]")
{
	Data data;
	String error;

	SECTION("armor hides the shirt")
	{
		const auto look = DescribeCharacter(data.project, data.looks, HeroModel, { 11, 10 }, error);
		REQUIRE(look);
		CHECK(Displays(*look) == std::vector<uint32>{ 201 });
		CHECK(look->completeCustomization);
	}

	SECTION("a shirt alone shows")
	{
		CHECK(Displays(*DescribeCharacter(data.project, data.looks, HeroModel, { 11 }, error)) == std::vector<uint32>{ 202 });
	}

	SECTION("the second weapon goes into the other hand")
	{
		const auto look = DescribeCharacter(data.project, data.looks, HeroModel, { 12, 12 }, error);
		REQUIRE(look);
		REQUIRE(look->worn.size() == 2);
		CHECK(look->worn[0].hand == item_hand::Main);
		CHECK(look->worn[1].hand == item_hand::Off);
	}

	SECTION("a shield is worn in the off hand")
	{
		const auto look = DescribeCharacter(data.project, data.looks, HeroModel, { 13 }, error);
		REQUIRE(look);
		CHECK(look->worn.at(0).hand == item_hand::Off);
	}

	SECTION("a ring is worn but not seen")
	{
		const auto look = DescribeCharacter(data.project, data.looks, HeroModel, { 15 }, error);
		REQUIRE(look);
		CHECK(look->worn.empty());
	}

	SECTION("nothing at all is fine")
	{
		CHECK(DescribeCharacter(data.project, data.looks, HeroModel, {}, error));
	}
}

TEST_CASE("Wrong items are named", "[figure_look]")
{
	Data data;
	String error;
	CHECK_FALSE(DescribeCharacter(data.project, data.looks, 77, {}, error));
	CHECK(error == "there is no model 77");
	CHECK_FALSE(DescribeCharacter(data.project, data.looks, HeroModel, { 99 }, error));
	CHECK(error == "there is no item 99");
	CHECK_FALSE(DescribeCharacter(data.project, data.looks, HeroModel, { 14 }, error));
	CHECK(error == "item 14 cannot be worn");
	CHECK_FALSE(DescribeCharacter(data.project, data.looks, HeroModel, { 10, 10 }, error));
	CHECK(error == "item 10 does not fit, its slot is taken");
	data.project.items.getById(10)->set_displayid(999);
	CHECK_FALSE(DescribeCharacter(data.project, data.looks, HeroModel, { 10 }, error));
	CHECK(error == "item 10 has the unknown display 999");
}

namespace
{
	/// Whether a point is in the picture of a camera that looks along -Z.
	bool InPicture(const FigureCamera& camera, const Vector3& point, const float aspect)
	{
		const float depth = camera.position.z - point.z;
		const float halfHeight = std::tan(camera.fovDegrees * 0.5f * 3.14159265f / 180.0f) * depth;
		return depth > 0.1f && std::abs(point.y - camera.target.y) <= halfHeight && std::abs(point.x - camera.target.x) <= halfHeight * aspect;
	}
}

TEST_CASE("The whole figure is in the picture", "[figure_look]")
{
	const float aspect = GENERATE(0.75f, 1.5f);
	const AABB bounds = GENERATE(AABB(Vector3(-0.5f, 0.0f, -0.3f), Vector3(0.5f, 1.9f, 0.3f)), AABB(Vector3(-2.0f, 0.0f, -0.5f), Vector3(2.5f, 1.2f, 0.5f)),
		AABB(Vector3(-0.1f, 0.0f, -0.1f), Vector3(0.1f, 0.1f, 0.1f)));
	const FigureCamera camera = FrameFigure(bounds, false, aspect);
	for (const float x : { bounds.min.x, bounds.max.x })
	{
		for (const float y : { bounds.min.y, bounds.max.y })
		{
			for (const float z : { bounds.min.z, bounds.max.z })
			{
				CHECK(InPicture(camera, Vector3(x, y, z), aspect));
			}
		}
	}

	// And it fills it: one step closer something is cut off.
	FigureCamera closer = camera;
	closer.position.z -= (camera.position.z - bounds.max.z) * 0.25f;
	CHECK_FALSE((InPicture(closer, Vector3(bounds.min.x, bounds.min.y, bounds.max.z), aspect) && InPicture(closer, bounds.max, aspect)));
}

TEST_CASE("The upper half shows the head larger", "[figure_look]")
{
	const AABB bounds(Vector3(-0.5f, 0.0f, -0.3f), Vector3(0.5f, 1.9f, 0.3f));
	const FigureCamera full = FrameFigure(bounds, false, 0.75f);
	const FigureCamera upper = FrameFigure(bounds, true, 0.75f);
	CHECK(upper.position.z < full.position.z);
	CHECK(InPicture(upper, Vector3(0.0f, 1.9f, 0.3f), 0.75f));
	CHECK_FALSE(InPicture(upper, Vector3(0.0f, 0.0f, 0.3f), 0.75f));
}

TEST_CASE("The picture is cut to what is visible of the figure", "[figure_look]")
{
	const AABB room(Vector3(-2.0f, 0.0f, -0.5f), Vector3(2.0f, 3.0f, 0.5f));
	const uint32 width = 300;
	const uint32 height = 400;
	const FigureCamera camera = FrameFigure(room, false, 0.75f);

	// A box from -0.5 to 1 m and from 0.2 to 1.9 m, drawn where the camera sees its middle
	std::vector<uint8> picture(static_cast<size_t>(width) * height * 4, 0);
	const float perPixel = 2.0f * std::tan(camera.fovDegrees * 0.5f * 3.14159265f / 180.0f) * (camera.position.z - camera.target.z) / height;
	for (uint32 y = 0; y < height; ++y)
	{
		for (uint32 x = 0; x < width; ++x)
		{
			const float worldX = camera.target.x + (x + 0.5f - width * 0.5f) * perPixel;
			const float worldY = camera.target.y - (y + 0.5f - height * 0.5f) * perPixel;
			picture[(static_cast<size_t>(y) * width + x) * 4 + 1] = worldX > -0.5f && worldX < 1.0f && worldY > 0.2f && worldY < 1.9f ? 40 : 0;
			picture[(static_cast<size_t>(y) * width + x) * 4 + 3] = 255;
		}
	}

	const AABB seen = VisibleBounds(picture, width, height, camera, room);
	CHECK(seen.min.x == Approx(-0.5f).margin(0.03f));
	CHECK(seen.max.x == Approx(1.0f).margin(0.03f));
	CHECK(seen.min.y == Approx(0.2f).margin(0.03f));
	CHECK(seen.max.y == Approx(1.9f).margin(0.03f));
	CHECK(seen.max.z == room.max.z);

	// Nothing to see: the room stays as it is
	std::fill(picture.begin(), picture.end(), static_cast<uint8>(0));
	CHECK(VisibleBounds(picture, width, height, camera, room).max.x == room.max.x);
}

TEST_CASE("The room for a figure follows its pose and leaves space for what sticks out", "[figure_look]")
{
	const AABB mesh(Vector3(-1.0f, 0.0f, -0.3f), Vector3(1.0f, 2.0f, 0.3f));
	const AABB posed = PosedBounds(mesh, { Vector3(-0.3f, 0.9f, 0.0f), Vector3(0.3f, 0.9f, 0.1f), Vector3(0.0f, 1.8f, 0.0f), Vector3(0.0f, 0.1f, 0.0f) });
	CHECK(posed.min.x < -0.3f);
	CHECK(posed.max.x > 0.3f);
	CHECK(posed.max.y >= 2.0f);
	CHECK(posed.min.y <= 0.0f);

	// Without a skeleton the mesh is all there is.
	CHECK(PosedBounds(mesh, {}).max.x == 1.0f);
}
