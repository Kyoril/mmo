// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Buying a spell from a trainer: who may buy, what it costs, and the scene everyone in sight sees when a spell
// was learned (the trainer casts, the student salutes and lights up). A refused purchase shows nothing.

#include "real_data_fixture.h"

#include "game_server/trainer_purchase.h"
#include "shared/proto_data/spell_visualizations.pb.h"

#include <string>
#include <tuple>
#include <vector>

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	constexpr uint32 SpellCost = 25;
	constexpr uint32 StartMoney = 100;
	constexpr uint32 TestSkillId = 1;

	/// Unit, visualization and event of a PlaySpellVisual packet.
	using PlayedVisual = std::tuple<uint64, uint32, uint8>;

	/// A client next to the player that remembers which spell visuals it was told to play.
	struct VisualWatcher final : TileSubscriber
	{
		explicit VisualWatcher(GameUnitS& unit)
			: unit(unit)
		{
			TileIndex2D index;
			unit.GetTileIndex(index);
			tile = &unit.GetWorldInstance()->GetGrid().RequireTile(index);
			tile->GetWatchers().add(this);
		}

		~VisualWatcher() override
		{
			tile->GetWatchers().remove(this);
		}

		GameUnitS& GetGameUnit() const override { return unit; }
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>&) override {}
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>&, game::spawn_reason::Type) override {}
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>&, game::despawn_reason::Type) override {}
		GameTime ClientToServerTime(const GameTime clientTimestamp) const override { return clientTimestamp; }
		GameTime ServerToClientTime(const GameTime serverTimestamp) const override { return serverTimestamp; }
		bool HasReceivedTimeSyncResponse() const override { return true; }
		bool IsObjectKnown(uint64) const override { return true; }

		void SendPacket(game::Protocol::OutgoingPacket&, const std::vector<char>& buffer, bool) override
		{
			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			game::IncomingPacket packet;
			REQUIRE(game::IncomingPacket::Start(packet, source) == receive_state::Complete);
			if (packet.GetId() != game::realm_client_packet::PlaySpellVisual)
			{
				return;
			}

			uint64 guid = 0;
			uint32 visualizationId = 0;
			uint8 visualEvent = 0;
			REQUIRE((packet >> io::read_packed_guid(guid) >> io::read<uint32>(visualizationId) >> io::read<uint8>(visualEvent)));
			played.emplace_back(guid, visualizationId, visualEvent);
		}

		GameUnitS& unit;
		VisibilityTile* tile = nullptr;
		std::vector<PlayedVisual> played;
	};

	struct TrainerFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> player = SpawnPlayer();
		std::shared_ptr<GameCreatureS> trainerUnit = SpawnCreature(*impUnit);
		proto::TrainerEntry trainer;
		VisualWatcher log{ *player };

		TrainerFixture()
		{
			trainer.set_id(1);
			trainer.set_name("Trainer");
			trainer.set_type(proto::TrainerEntry_TrainerType_CLASS_TRAINER);
			trainer.set_classid(MainClassId);

			auto* offer = trainer.add_spells();
			offer->set_spell(BiteSpellId);
			offer->set_spellcost(SpellCost);
			offer->set_reqlevel(1);

			player->Set<uint32>(object_fields::Money, StartMoney);
		}

		TrainerPurchaseResult Buy(const uint32 spellId = BiteSpellId)
		{
			return BuyTrainerSpell(*player, *trainerUnit, trainer, spellId);
		}
	};
}

TEST_CASE_METHOD(TrainerFixture, "Everyone in sight sees a trainer teach a spell", "[trainer]")
{
	SECTION("Class trainer")
	{
	}

	SECTION("Skill trainer")
	{
		trainer.set_type(proto::TrainerEntry_TrainerType_SKILL_TRAINER);
		trainer.clear_classid();
		trainer.mutable_spells(0)->set_reqskill(TestSkillId);
		trainer.mutable_spells(0)->set_reqskillval(1);
		player->GetTradeSkills().LearnOrRaise(TestSkillId, 75);
	}

	const TrainerPurchaseResult result = Buy();
	CHECK(result.learned);
	CHECK_FALSE(result.error.has_value());
	CHECK(player->HasSpell(BiteSpellId));
	CHECK(player->Get<uint32>(object_fields::Money) == StartMoney - SpellCost);

	// The trainer's part, then the student's.
	CHECK(log.played == std::vector<PlayedVisual>{
		{ trainerUnit->GetGuid(), TrainerSpellLearnedVisualId, static_cast<uint8>(proto::CAST_SUCCEEDED) },
		{ player->GetGuid(), TrainerSpellLearnedVisualId, static_cast<uint8>(proto::IMPACT) } });
}

TEST_CASE_METHOD(TrainerFixture, "A refused purchase costs nothing and shows nothing", "[trainer]")
{
	uint32 spellId = BiteSpellId;
	uint32 money = StartMoney;
	bool knownBefore = false;
	std::optional<trainer_result::Type> expected;

	SECTION("Not enough money")
	{
		money = SpellCost - 1;
		player->Set<uint32>(object_fields::Money, money);
		expected = trainer_result::FailedNotEnoughMoney;
	}

	SECTION("Class level too low, although the character level would do")
	{
		trainer.mutable_spells(0)->set_reqlevel(3);
		REQUIRE(player->GetLevel() >= 3);
		expected = trainer_result::FailedLevelTooLow;
	}

	SECTION("Skill too low")
	{
		trainer.mutable_spells(0)->set_reqskill(TestSkillId);
		trainer.mutable_spells(0)->set_reqskillval(2);
		player->GetTradeSkills().LearnOrRaise(TestSkillId, 75);
		expected = trainer_result::FailedSkillTooLow;
	}

	SECTION("Trainer of another class")
	{
		trainer.set_classid(OtherClassId);
		expected = trainer_result::FailedWrongClass;
	}

	SECTION("Spell already known")
	{
		player->AddSpell(BiteSpellId);
		knownBefore = true;
	}

	SECTION("Spell not sold here")
	{
		spellId = HowlSpellId;
	}

	const TrainerPurchaseResult result = Buy(spellId);
	CHECK_FALSE(result.learned);
	CHECK(result.error == expected);
	CHECK(player->HasSpell(spellId) == knownBefore);
	CHECK(player->Get<uint32>(object_fields::Money) == money);
	CHECK(log.played.empty());
}

TEST_CASE_METHOD(TrainerFixture, "A spell learned without a trainer shows nothing", "[trainer]")
{
	player->AddSpell(BiteSpellId);
	CHECK(player->HasSpell(BiteSpellId));
	CHECK(log.played.empty());
}

TEST_CASE_METHOD(real_data::RealDataFixture, "The shipped visual of a learned spell has a part for the trainer and one for the student", "[trainer]")
{
	REQUIRE_REAL_DATA();
	REQUIRE(real_data::LoadManager(project.spellVisualizations, "spell_visualizations.data"));

	const auto* visual = project.spellVisualizations.getById(TrainerSpellLearnedVisualId);
	REQUIRE(visual);
	CHECK(visual->name() == "Trainer - Spell Learned");
	REQUIRE(visual->kits_by_event().contains(proto::CAST_SUCCEEDED));
	REQUIRE(visual->kits_by_event().contains(proto::IMPACT));

	const auto& trainerKits = visual->kits_by_event().at(proto::CAST_SUCCEEDED).kits();
	const auto& studentKits = visual->kits_by_event().at(proto::IMPACT).kits();

	// The server names one unit per event, and nothing ends a visual played by id: only one-shots for the caster.
	std::vector<String> clips;
	for (const auto* kits : { &trainerKits, &studentKits })
	{
		for (const auto& kit : *kits)
		{
			CHECK(kit.scope() == proto::CASTER);
			CHECK_FALSE(kit.loop());
			CHECK(kit.delay_ms() == (kits == &studentKits ? 400 : 0));
			if (kit.has_animation_name())
			{
				clips.push_back(kit.animation_name());
			}
		}
	}

	// The two human skeletons name the salute differently; the client skips the clip a skeleton lacks.
	CHECK(clips == std::vector<String>{ "CastRelease", "EmoteSalute", "EmoteSalute01" });
}
