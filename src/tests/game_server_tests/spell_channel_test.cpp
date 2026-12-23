// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The life of a channel, played with Fire Barrage (150), which triggers its damage spell from a periodic
// aura on the caster. Clients learn only from ChannelStart and ChannelUpdate(0) that a channel runs, so
// each start needs its end, and a channel that never ran must not be announced.

#include "real_data_fixture.h"

using namespace mmo;
using namespace mmo::real_data;

namespace
{
	constexpr uint32 FireBarrageId = 150;
	constexpr uint32 FireBarrageTickId = 152;

	struct ChannelFixture : RealDataFixture
	{
		/// @returns False if the data submodule is not there.
		bool Prepare()
		{
			if (!LoadRealData())
			{
				return false;
			}

			mage = SpawnCharacter(Mage);
			dummy = Spawn(TrainingDummyUnitId, Vector3(8.0f, 0.0f, 0.0f));
			log = std::make_unique<CastPacketLog>(*mage);
			return true;
		}

		SpellCastResult Channel()
		{
			SpellTargetMap target;
			target.SetTargetMap(spell_cast_target_flags::Unit);
			target.SetUnitTarget(dummy->GetGuid());
			return mage->CastSpell(target, Spell(FireBarrageId), Spell(FireBarrageId).casttime(), false, 0, true);
		}

		bool OnCooldown()
		{
			const proto::SpellEntry& spell = Spell(FireBarrageId);
			return mage->SpellHasCooldown(spell.id(), spell.category(), spell.cooldownflags());
		}

		std::shared_ptr<GamePlayerS> mage;
		std::shared_ptr<GameCreatureS> dummy;
		// Leaves the world before the units it watches
		std::unique_ptr<CastPacketLog> log;
	};
}

#define REQUIRE_CHANNEL_DATA() \
	if (!Prepare()) \
	{ \
		WARN("Skipped: editor data not found at " << EditorDataDir().string()); \
		return; \
	}

TEST_CASE_METHOD(ChannelFixture, "A channel is reported as started, runs to its end and keeps its cooldown", "[channel]")
{
	REQUIRE_CHANNEL_DATA();
	RestorePower(*mage);

	// The result was once read from the freed cast state, and the client dropped the cooldown.
	CHECK(Channel() == spell_cast_result::CastOkay);
	CHECK(OnCooldown());
	CHECK(log->channelStarts == 1);

	REQUIRE(RunUntil([&] { return !mage->IsCasting(); }));
	CHECK(log->channelEnds == 1);
	CHECK(log->failures == 0);
	CHECK(log->CountGone(FireBarrageTickId) >= 2);
	mage->SetGlobalCooldown(0);
	CHECK(OnCooldown());
}

TEST_CASE_METHOD(ChannelFixture, "A channel ends at once when it is stopped after a tick or loses its target", "[channel]")
{
	REQUIRE_CHANNEL_DATA();
	// Long enough that it never ends by itself here
	Spell(FireBarrageId).set_casttime(60000);
	Spell(FireBarrageId).set_duration(60000);
	Spell(FireBarrageId).mutable_effects(0)->set_amplitude(100);
	RestorePower(*mage);

	REQUIRE(Channel() == spell_cast_result::CastOkay);
	// A tick is a cast of its own and must not take the place of the channel.
	REQUIRE(RunUntil([&] { return log->CountGone(FireBarrageTickId) >= 1; }));
	REQUIRE(mage->IsCasting());
	REQUIRE(log->channelEnds == 0);

	SECTION("Stopped")
	{
		mage->CancelCast(spell_interrupt_flags::Any, 0);
	}

	SECTION("Target gone")
	{
		world->RemoveGameObject(*dummy);
	}

	CHECK_FALSE(mage->IsCasting());
	CHECK(log->channelEnds == 1);

	const uint32 ticks = log->CountGone(FireBarrageTickId);
	RunFor(std::chrono::milliseconds(300));
	CHECK(log->CountGone(FireBarrageTickId) == ticks);
	CHECK(log->channelStarts == 1);
}

TEST_CASE_METHOD(ChannelFixture, "A channel the caster can not pay for is never announced", "[channel]")
{
	REQUIRE_CHANNEL_DATA();
	mage->Set<uint32>(object_fields::Mana, Spell(FireBarrageId).cost() - 1);

	Channel();
	CHECK_FALSE(mage->IsCasting());
	CHECK(log->channelStarts == 0);
	CHECK(log->failures == 1);
	Settle();
	CHECK(log->CountGone(FireBarrageTickId) == 0);
}
