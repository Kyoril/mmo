// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "../game_client_tests/fake_audio.h"

#include "client_data/project.h"
#include "game_client/spell_visualization_service.h"
#include "scene_graph/mesh.h"

using namespace mmo;

// Units of the shard a player leaves disappear without the events that normally end their spell
// effects: the end of the cast happens on a world node that no longer talks to this client.
TEST_CASE("Effects of a unit that is left behind in another shard end", "[spell_visual_forget]")
{
	TestScene scene;
	TestNetClient net;
	FakeAudio audio;

	proto_client::Project project;
	auto* visualization = project.spellVisualizations.add(5);
	REQUIRE(visualization);
	auto* kit = (*visualization->mutable_kits_by_event())[static_cast<uint32>(proto_client::CASTING)].add_kits();
	kit->set_loop(true);
	kit->add_sounds("Sound/Cast.wav");
	kit->mutable_light()->set_intensity(2.0f);
	kit->mutable_light()->set_range(5.0f);
	kit->mutable_light()->set_fade_out_time(0.5f);

	auto* spell = project.spells.add(7);
	REQUIRE(spell);
	spell->set_visualization_id(5);

	SpellVisualizationService& service = SpellVisualizationService::Get();
	service.Reset();
	service.Initialize(project, &audio, nullptr);

	TestGameUnit left(scene, net, project, 0);
	left.SetGuidForTest(11);
	left.SetEntityForTest(*scene.CreateEntity("Left", std::make_shared<Mesh>("Left")));
	TestGameUnit staying(scene, net, project, 0);
	staying.SetGuidForTest(12);
	staying.SetEntityForTest(*scene.CreateEntity("Staying", std::make_shared<Mesh>("Staying")));

	service.Apply(SpellVisualizationService::Event::Casting, *spell, &left, {});
	service.Apply(SpellVisualizationService::Event::Casting, *spell, &staying, {});
	service.Update(1.0f);
	REQUIRE(audio.startedChannels.size() == 2);
	REQUIRE(scene.GetAllLights().size() == 2);

	service.ForgetActor(left);
	CHECK(scene.GetAllLights().size() == 1);

	service.Update(1.0f);
	service.Update(1.0f);
	CHECK(audio.stoppedChannels.contains(audio.startedChannels[0]));
	CHECK_FALSE(audio.stoppedChannels.contains(audio.startedChannels[1]));

	service.ForgetActor(staying);
	service.Reset();
}
