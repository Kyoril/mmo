// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Actions of a moving unit (attack swings, casts, flinches) play on the upper body only, while the
// legs keep running.

#include "catch.hpp"

#include "game_client/animation/animation_layers.h"
#include "scene_graph/animation.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/animation_track.h"
#include "scene_graph/bone.h"
#include "scene_graph/skeleton.h"

using namespace mmo;

namespace
{
	Quaternion Yaw(const float degrees)
	{
		return Quaternion(Radian(degrees * 3.14159265f / 180.0f), Vector3::UnitY);
	}

	/// A minimal character rig: pelvis with a leg and a spine that carries an arm.
	struct BodyLayerFixture
	{
		Skeleton skeleton{ "TestRig" };
		Bone* pelvis;
		Bone* thigh;
		Bone* spine;
		Bone* arm;
		AnimationStateSet states;
		AnimationState* run{ nullptr };
		AnimationState* swing{ nullptr };
		BodyMask mask;

		BodyLayerFixture()
		{
			pelvis = skeleton.CreateBone("pelvis");
			thigh = skeleton.CreateBone("thigh_l");
			spine = skeleton.CreateBone("spine_01");
			arm = skeleton.CreateBone("upperarm_l");
			pelvis->AddChild(*thigh);
			pelvis->AddChild(*spine);
			spine->AddChild(*arm);
			skeleton.SetBindingPose();

			AddClip("Run", 80.0f, 20.0f, 0.0f, 0.0f);
			AddClip("Swing", 10.0f, -30.0f, 15.0f, 40.0f);
			skeleton.InitAnimationState(states);

			run = states.GetAnimationState("Run");
			swing = states.GetAnimationState("Swing");
			swing->SetLoop(false);
			run->SetWeight(1.0f);
			run->SetEnabled(true);
			mask.Build(&skeleton);
		}

		void AddClip(const String& name, const float pelvisYaw, const float thighYaw, const float spineYaw, const float armYaw)
		{
			Animation& clip = skeleton.CreateAnimation(name, 1.0f);
			const std::pair<Bone*, float> tracks[] = { { pelvis, pelvisYaw }, { thigh, thighYaw }, { spine, spineYaw }, { arm, armYaw } };
			for (const auto& [bone, yaw] : tracks)
			{
				NodeAnimationTrack* track = clip.CreateNodeTrack(bone->GetHandle(), bone);
				for (const float time : { 0.0f, 1.0f })
				{
					track->CreateNodeKeyFrame(time)->SetRotation(Yaw(yaw));
				}
			}
		}

		void Pose()
		{
			skeleton.PrepareAnimationsForSampling(states);
			skeleton.SetAnimationState(states);
		}
	};

	bool SameRotation(const Quaternion& a, const Quaternion& b)
	{
		return std::abs(a.Dot(b)) > 0.9999f;
	}
}

TEST_CASE_METHOD(BodyLayerFixture, "An action of a moving unit leaves the legs to the run clip", "[body_layers]")
{
	ActionLayer action;
	action.Start(*swing, false);
	action.ApplyBodyMask(mask, 0.0f);
	Pose();

	CHECK(SameRotation(pelvis->GetOrientation(), Yaw(80.0f)));
	CHECK(SameRotation(thigh->GetOrientation(), Yaw(20.0f)));
	CHECK(SameRotation(arm->GetOrientation(), Yaw(40.0f)));

	// The hips are turned by the run clip, but the swing still points where its clip aims it.
	CHECK(SameRotation(pelvis->GetOrientation() * spine->GetOrientation(), Yaw(25.0f)));
}

TEST_CASE_METHOD(BodyLayerFixture, "An action of a standing unit takes the whole body", "[body_layers]")
{
	ActionLayer action;
	action.Start(*swing, false);
	action.ApplyBodyMask(mask, 1.0f);
	Pose();

	CHECK(SameRotation(pelvis->GetOrientation(), Yaw(10.0f)));
	CHECK(SameRotation(thigh->GetOrientation(), Yaw(-30.0f)));
	CHECK(SameRotation(spine->GetOrientation(), Yaw(15.0f)));
	CHECK(SameRotation(arm->GetOrientation(), Yaw(40.0f)));
}

TEST_CASE_METHOD(BodyLayerFixture, "A finished action leaves nothing behind on its clip", "[body_layers]")
{
	ActionLayer action;
	action.Start(*swing, false);
	action.ApplyBodyMask(mask, 0.0f);
	action.AdvanceTime(1.0f);
	action.Update(1.0f, 0.25f);
	Pose();

	CHECK_FALSE(action.IsActive());
	CHECK_FALSE(swing->IsEnabled());
	CHECK_FALSE(swing->HasBlendMask());
	CHECK(swing->GetLayer() == animation_layer::Base);
	CHECK(SameRotation(spine->GetOrientation(), Yaw(0.0f)));
	CHECK(SameRotation(pelvis->GetOrientation(), Yaw(80.0f)));
}

TEST_CASE_METHOD(BodyLayerFixture, "A spell loop fades in over the run clip and out again", "[body_layers]")
{
	SpellLoopLayer loop;
	loop.Update(swing, mask, 0.0f, 0.125f, 0.25f);
	CHECK(swing->GetWeight() == Approx(0.5f));

	loop.Update(swing, mask, 0.0f, 0.125f, 0.25f);
	Pose();
	CHECK(SameRotation(thigh->GetOrientation(), Yaw(20.0f)));
	CHECK(SameRotation(arm->GetOrientation(), Yaw(40.0f)));

	loop.Update(nullptr, mask, 0.0f, 0.25f, 0.25f);
	CHECK_FALSE(loop.IsActive());
	CHECK(swing->GetLayer() == animation_layer::Base);
}

TEST_CASE_METHOD(BodyLayerFixture, "The locomotion layer leaves a clip alone that plays as an action", "[body_layers]")
{
	LocomotionLayer locomotion;
	const WeightedAnimClip clip{ swing, 1.0f, 2.0f };
	locomotion.SetDesired(&clip, 1);
	locomotion.ApplyWeights(0.1f, 0.25f);

	ActionLayer action;
	action.Start(*swing, false);
	locomotion.AdvanceTime(0.25f);
	CHECK(swing->GetTimePosition() == Approx(0.0f));

	// Once the action is over the clip is locomotion again, at the rate it is wanted with.
	action.Cancel();
	locomotion.ApplyWeights(0.1f, 0.25f);
	locomotion.AdvanceTime(0.25f);
	CHECK(swing->IsEnabled());
	CHECK(swing->GetTimePosition() == Approx(0.5f));
}

TEST_CASE("A rig without a spine_01 bone plays its actions on the whole body", "[body_layers]")
{
	Skeleton skeleton{ "Animal" };
	skeleton.CreateBone("Body");

	BodyMask mask;
	mask.Build(&skeleton);
	CHECK_FALSE(mask.IsValid());

	AnimationStateSet states;
	AnimationState* bite = states.CreateAnimationState("Bite", 0.0f, 1.0f, 1.0f, true);
	mask.Apply(*bite, animation_layer::Action, 0.0f);
	CHECK_FALSE(bite->HasBlendMask());
	CHECK(bite->GetLayer() == animation_layer::Action);
}
