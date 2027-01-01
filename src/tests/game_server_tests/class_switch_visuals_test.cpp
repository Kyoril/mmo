// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Data test: every spell that switches the class shows and sounds like something, while it is cast and
// when it succeeds (docs/multi_class_system.md, "Class switching"). Reads the shipped data; skips where
// the data submodules are absent.

#include "catch.hpp"
#include "real_data_fixture.h"

#include <map>
#include <set>

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	/// What the kits of one event do together.
	struct EventFeedback
	{
		std::set<std::string> animations;
		uint32 particles = 0;
		uint32 sounds = 0;
		uint32 lights = 0;
		uint32 timedTints = 0;
	};

	/// Sums up the kits of an event and checks the rules that hold for each of them.
	EventFeedback CollectFeedback(const proto::SpellVisualization& visualization, const proto::SpellVisualEvent event,
		const proto::SoundManager& sounds)
	{
		EventFeedback feedback;

		const auto it = visualization.kits_by_event().find(static_cast<uint32>(event));
		if (it == visualization.kits_by_event().end())
		{
			return feedback;
		}

		const std::filesystem::path clientDataDir = EditorDataDir().parent_path().parent_path() / "client";
		const bool hasClientData = std::filesystem::is_directory(clientDataDir / "Particles");

		// Only the end of the cast stops a loop, so kits of any other event must end by themselves.
		const bool casting = event == proto::CASTING;

		for (const proto::SpellKit& kit : it->second.kits())
		{
			CHECK(kit.scope() == proto::CASTER);

			// duration_ms would change the speed of the clip.
			CHECK_FALSE(kit.has_duration_ms());

			if (!kit.animation_name().empty())
			{
				CHECK(kit.loop() == casting);
				feedback.animations.insert(kit.animation_name());
			}

			for (const std::string& particle : kit.particles())
			{
				INFO("particle " << particle);
				CHECK((!hasClientData || std::filesystem::is_regular_file(clientDataDir / particle)));
				++feedback.particles;
			}

			for (const uint32 soundId : kit.sound_ids())
			{
				INFO("sound " << soundId);
				const proto::SoundEntry* sound = sounds.getById(soundId);
				REQUIRE(sound);
				CHECK(sound->looped() == casting);
				CHECK(kit.loop() == casting);
				++feedback.sounds;
			}

			if (kit.has_light())
			{
				CHECK(kit.light().intensity() > 0.0f);
				++feedback.lights;
			}

			if (kit.has_tint())
			{
				CHECK(kit.tint().duration_ms() > 0);
				++feedback.timedTints;
			}
		}

		return feedback;
	}
}

TEST_CASE_METHOD(RealDataFixture, "Every class switch spell is seen and heard while it is cast and when it succeeds", "[class_switch_visuals]")
{
	REQUIRE_REAL_DATA();
	REQUIRE(LoadManager(project.spellVisualizations, "spell_visualizations.data"));
	REQUIRE(LoadManager(project.sounds, "sounds.data"));

	// The spells that switch to a class, by the class
	std::map<uint32, std::vector<const proto::SpellEntry*>> switchSpells;
	for (const proto::SpellEntry& spell : project.spells.getTemplates().entry())
	{
		for (const auto& effect : spell.effects())
		{
			if (effect.type() == spell_effects::ChangeClass)
			{
				switchSpells[static_cast<uint32>(effect.miscvaluea())].push_back(&spell);
			}
		}
	}

	std::set<uint32> usedVisualizations;
	for (const proto::ClassEntry& classEntry : project.classes.getTemplates().entry())
	{
		INFO("class " << classEntry.id() << " " << classEntry.name());
		REQUIRE_FALSE(switchSpells[classEntry.id()].empty());

		for (const proto::SpellEntry* spell : switchSpells[classEntry.id()])
		{
			INFO("spell " << spell->id() << " " << spell->name());
			REQUIRE(spell->has_visualization_id());

			const proto::SpellVisualization* visualization = project.spellVisualizations.getById(spell->visualization_id());
			REQUIRE(visualization);

			// Each class has a look of its own.
			CHECK(usedVisualizations.insert(visualization->id()).second);

			{
				INFO("while casting");
				const EventFeedback casting = CollectFeedback(*visualization, proto::CASTING, project.sounds);
				CHECK(casting.animations == std::set<std::string>{ "CastLoop" });
				CHECK(casting.particles > 0);
				CHECK(casting.sounds == 1);
				CHECK(casting.lights > 0);
			}

			{
				INFO("when it succeeds");
				const EventFeedback succeeded = CollectFeedback(*visualization, proto::CAST_SUCCEEDED, project.sounds);
				CHECK(succeeded.animations == std::set<std::string>{ "CastRelease" });
				CHECK(succeeded.particles > 0);
				CHECK(succeeded.sounds == 1);
				CHECK(succeeded.lights > 0);
				CHECK(succeeded.timedTints > 0);
			}

			// A cancelled cast only ends: nothing bursts.
			CHECK(visualization->kits_by_event().count(static_cast<uint32>(proto::CANCEL_CAST)) == 0);
		}
	}
}
