// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Creatures get their weapons from the item displays of their model, not from equipment. They hold
// them in the hand while they fight, in the stance of that weapon, and wear them on the back or the
// belt otherwise.

#include "catch.hpp"

#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "client_data/project.h"
#include "game/field_map.h"
#include "game/movement_type.h"
#include "game/object_type_id.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/tag_point.h"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 ModelId = 91;
	constexpr uint32 SwordDisplay = 29;
	constexpr uint32 ShieldDisplay = 99;
	constexpr uint32 StaffDisplay = 76;
	constexpr uint32 HelmetDisplay = 84;
	constexpr uint32 SwordSubclass = 1;

	/// The skeleton of a humanoid, reduced to the bones items are attached to.
	std::shared_ptr<Mesh> MakeHumanoidMesh()
	{
		auto skeleton = std::make_shared<Skeleton>("CreatureWeaponDraw");
		Bone* root = skeleton->CreateBone("Root", 0);
		uint16 handle = 1;
		for (const char* name : { "hand_r", "Weapon_R", "lowerarm_l", "Hip_L", "Back_M", "head" })
		{
			root->AddChild(*skeleton->CreateBone(name, handle++));
		}
		skeleton->SetBindingPose();
		for (const char* clip : { "Idle", "UnarmedReady", "UnarmedAttack01", "1HReady", "Attack_1H_01" })
		{
			skeleton->CreateAnimation(clip, 1.0f);
		}

		auto mesh = std::make_shared<Mesh>("CreatureWeaponDraw");
		mesh->SetSkeleton(skeleton);
		return mesh;
	}

	/// Adds an item display with a mesh which changes between two bones with the draw state.
	void AddWeapon(proto_client::Project& project, const uint32 id, const char* drawnBone, const char* sheathBone)
	{
		auto* display = project.itemDisplays.add(id);
		REQUIRE(display);
		display->set_name("Weapon");
		auto* variant = display->add_variants();
		variant->set_model(0);
		variant->set_mesh("CreatureWeaponDrawItem");
		variant->mutable_attached_bone_drawn()->set_bone_name(drawnBone);
		variant->mutable_attached_bone_sheath()->set_bone_name(sheathBone);
	}

	/// A creature fighting with a sword and a shield, carrying a staff and wearing a helmet.
	struct ArmedCreature
	{
		TestScene scene;
		TestNetClient net;
		proto_client::Project project;
		std::shared_ptr<TestGameUnit> unit;

		/// @param fighting Whether the creature is already fighting when its model is set up, as if
		///        it came into sight in the middle of a fight.
		explicit ArmedCreature(const bool fighting = false)
		{
			MeshManager::Get().CreateManual("CreatureWeaponDrawItem");

			AddWeapon(project, SwordDisplay, "hand_r", "Hip_L");
			AddWeapon(project, ShieldDisplay, "lowerarm_l", "Back_M");
			AddWeapon(project, StaffDisplay, "Weapon_R", "Back_M");

			auto* swords = project.itemSubclasses.add(SwordSubclass);
			REQUIRE(swords);
			swords->set_name("One-Handed Sword");
			swords->set_itemclass(1);
			swords->set_readyanimation("1HReady");
			swords->add_attackanimation("Attack_1H_01");
			project.itemDisplays.getById(SwordDisplay)->set_weapon_subclass(SwordSubclass);

			auto* helmet = project.itemDisplays.add(HelmetDisplay);
			REQUIRE(helmet);
			helmet->set_name("Helmet");
			auto* variant = helmet->add_variants();
			variant->set_model(0);
			variant->set_mesh("CreatureWeaponDrawItem");
			variant->mutable_attached_bone_default()->set_bone_name("head");

			auto* model = project.models.add(ModelId);
			REQUIRE(model);
			model->set_name("Bandit");
			model->set_filename("CreatureWeaponDraw");
			for (const uint32 display : { SwordDisplay, ShieldDisplay, StaffDisplay, HelmetDisplay })
			{
				model->add_item_displays(display);
			}

			unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetGuidForTest(11);
			unit->SetEntityForTest(*scene.CreateEntity("Creature", MakeHumanoidMesh()));
			if (fighting)
			{
				SendFlags(unit_flags::Attacking);
			}
			unit->ApplyModelItemDisplays(*model);
		}

		/// Delivers a value update of the unit flags, as the world server sends it.
		void SendFlags(const uint32 flags) const
		{
			FieldMap<uint32> fields;
			fields.Initialize(object_fields::UnitFieldCount);
			fields.MarkAllAsUnchanged();
			fields.SetFieldValue<uint32>(object_fields::Flags, flags);
			fields.MarkAsChanged(object_fields::Flags);

			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			io::Writer writer(sink);
			writer << io::write<uint32>(object_update_flags::None);
			fields.SerializeChanges(writer);
			for (int i = 0; i < movement_type::Count; ++i)
			{
				writer << io::write<float>(1.0f);
			}

			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			io::Reader reader(source);
			unit->Deserialize(reader, false);
			REQUIRE(reader);
			REQUIRE(unit->Get<uint32>(object_fields::Flags) == flags);
		}

		/// The mesh an item display attached to the creature.
		[[nodiscard]] Entity* GetItem(const uint32 display) const
		{
			const String name = "Creature_ITEM_" + std::to_string(display);
			REQUIRE(scene.HasEntity(name));
			return scene.GetEntity(name);
		}

		/// The bone the mesh of an item display hangs on.
		[[nodiscard]] String GetBone(const uint32 display) const
		{
			const Node* tagPoint = GetItem(display)->GetParentNode();
			REQUIRE(tagPoint);
			REQUIRE(tagPoint->GetParent());
			return tagPoint->GetParent()->GetName();
		}

		/// Whether the creature plays a clip after it had time to blend into it.
		[[nodiscard]] bool Plays(const char* clip) const
		{
			unit->UpdateAnimation(0.5f, false);
			unit->UpdateAnimation(0.5f, false);
			return unit->GetEntity()->GetAnimationState(clip)->IsEnabled();
		}
	};
}

TEST_CASE("A creature draws its weapons when it attacks and sheathes them afterwards", "[creature_weapon_draw]")
{
	const ArmedCreature creature;
	CHECK(creature.GetBone(SwordDisplay) == "Hip_L");
	CHECK(creature.GetBone(ShieldDisplay) == "Back_M");
	CHECK(creature.GetBone(StaffDisplay) == "Back_M");
	CHECK(creature.GetBone(HelmetDisplay) == "head");

	// Twice, because a creature which evades and is pulled again draws them again.
	for (int fight = 0; fight < 2; ++fight)
	{
		creature.SendFlags(unit_flags::Attacking);
		CHECK(creature.GetBone(SwordDisplay) == "hand_r");
		CHECK(creature.GetBone(ShieldDisplay) == "lowerarm_l");
		CHECK(creature.GetBone(StaffDisplay) == "Weapon_R");
		CHECK(creature.GetBone(HelmetDisplay) == "head");

		creature.SendFlags(0);
		CHECK(creature.GetBone(SwordDisplay) == "Hip_L");
		CHECK(creature.GetBone(ShieldDisplay) == "Back_M");
		CHECK(creature.GetBone(StaffDisplay) == "Back_M");
		CHECK(creature.GetBone(HelmetDisplay) == "head");
	}
}

TEST_CASE("A creature that comes into sight fighting sheathes its weapons after the fight", "[creature_weapon_draw]")
{
	const ArmedCreature creature(true);
	CHECK(creature.GetBone(SwordDisplay) == "hand_r");
	CHECK(creature.GetBone(ShieldDisplay) == "lowerarm_l");

	creature.SendFlags(0);
	CHECK(creature.GetBone(SwordDisplay) == "Hip_L");
	CHECK(creature.GetBone(ShieldDisplay) == "Back_M");
}

TEST_CASE("Other unit flags leave a creature's weapons where they are", "[creature_weapon_draw]")
{
	const ArmedCreature creature;
	creature.SendFlags(unit_flags::InCombat);
	CHECK(creature.GetBone(SwordDisplay) == "Hip_L");

	creature.SendFlags(unit_flags::InCombat | unit_flags::Attacking);
	const Node* drawn = creature.GetItem(SwordDisplay)->GetParentNode();
	CHECK(creature.GetBone(SwordDisplay) == "hand_r");

	// Still the same attachment: the sword is not taken off and put back on.
	creature.SendFlags(unit_flags::Attacking);
	CHECK(creature.GetItem(SwordDisplay)->GetParentNode() == drawn);
}

TEST_CASE("A creature fights in the stance of its weapon", "[creature_weapon_draw]")
{
	ArmedCreature creature;
	CHECK(creature.Plays("Idle"));

	creature.SendFlags(unit_flags::Attacking);
	CHECK(creature.Plays("1HReady"));
	CHECK_FALSE(creature.Plays("UnarmedReady"));
	CHECK(creature.unit->NotifyAttackSwingEvent());
	CHECK(creature.Plays("Attack_1H_01"));
	CHECK_FALSE(creature.Plays("UnarmedAttack01"));

	// Turned into something without a weapon, it fights with its fists again.
	creature.unit->CancelOneShotAnimation();
	proto_client::ModelDataEntry unarmed;
	creature.unit->ApplyModelItemDisplays(unarmed);
	CHECK(creature.Plays("UnarmedReady"));
	CHECK_FALSE(creature.Plays("1HReady"));
	CHECK(creature.unit->NotifyAttackSwingEvent());
	CHECK(creature.Plays("UnarmedAttack01"));
}
