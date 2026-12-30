// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "game_server/spells/aura_container.h"
#include "game_server/objects/game_unit_s.h"
#include "game_server/spells/spell_cast.h"
#include "game_server/spells/spell_cast_context.h"
#include "game_server/spells/spell_target_resolver.h"
#include "game_server/spells/channeling_cast_state.h"
#include "game/spell.h"

namespace mmo
{

	///
	class SingleCastState final
		: public CastState
		, public std::enable_shared_from_this<SingleCastState>
	{
	private:
		SingleCastState(const SingleCastState& other) = delete;
		SingleCastState& operator=(const SingleCastState& other) = delete;

	public:

		explicit SingleCastState(
			SpellCast& cast,
			const proto::SpellEntry& spell,
			const SpellTargetMap& target,
			GameTime castTime,
			bool isProc = false,
			uint64 itemGuid = 0,
			const SubSpellOrigin& origin = {});

		void Activate() override;

		SpellCastResult StartCast(
			SpellCast& cast,
			const proto::SpellEntry& spell,
			const SpellTargetMap& target,
			GameTime castTime,
			bool doReplacePreviousCast,
			uint64 itemGuid) override;

		void StopCast(SpellInterruptFlags reason, GameTime interruptCooldown = 0) override;

		void AbandonCast() override;

		void OnUserStartsMoving() override;

		void FinishChanneling() override;

		const proto::SpellEntry* GetSpell() const override { return m_hasFinished ? nullptr : &m_spell; }

		/// @returns The cast time in milliseconds after spell mods and casting speed auras.
		GameTime GetCastTime() const { return m_castTime; }

		/// @returns The result of Activate(): CastOkay unless the cast failed validation.
		SpellCastResult GetActivationResult() const { return m_activationResult; }

	private:
		bool Validate();
		bool ValidatePlayerRequirements();
		bool ValidateCasterRequirements();
		bool ValidateTargetRequirements(GameUnitS* unitTarget);
		/// Checks the caster's equipped weapons against the spell and ends the cast with FailedEquippedItemRequirement if they do not satisfy it. Passive spells are not checked.
		bool ValidateWeaponRequirement(GamePlayerS& playerCaster);
		[[nodiscard]] bool ShouldStartCooldownOnCastStart() const;

		/// Whether this cast is subject to the global cooldown. Every cast triggers and respects
		/// the global cooldown unless it is a proc/triggered cast or the spell is flagged
		/// spell_cooldown_flags::NoGlobalCooldown.
		[[nodiscard]] bool IsAffectedByGlobalCooldown() const;

		/// Triggers the global cooldown on the caster if this cast is affected by it.
		/// @returns The applied global cooldown duration in milliseconds (0 if not affected).
		GameTime TriggerGlobalCooldown();
		void NotifyCastEnded(bool succeeded);
		GameUnitS* ResolveUnitTarget() const;
		void ConnectTargetSignals(GameUnitS* unitTarget);

		template<class T>
		bool HasAttributes(uint32 index, T attributes)
		{
			return (m_spell.attributes(index) & static_cast<uint32>(attributes)) != 0;
		}

		std::shared_ptr<GameUnitS> GetEffectUnitTarget(const proto::SpellEffect& effect);

	private:

	private:
		/// @brief Checks that the item the spell is cast from is still there and has it used up, if it is used up by
		///        the cast. Call it before the costs are paid, as the item can be one of the reagents.
		/// @param delayed True to take the item only after the effects of the spell have been applied.
		/// @return False if the item is gone. Reports nothing to the client.
		bool ConsumeItem(bool delayed = true);

		bool ConsumeReagents(bool delayed = true);

		bool ConsumePower();

		/// @brief Calculates the final cooldown for this spell after applying spell mods.
		/// @return The final cooldown in milliseconds, or 0 if no cooldown.
		GameTime CalculateFinalCooldown() const;

		void ApplyCooldown(GameTime cooldownTimeMs, GameTime categoryCooldownTimeMs);

		/// Puts the spell on its cooldown, as announced to the client in the SpellGo packet.
		/// Called from ApplyAllEffects, and already when a projectile is launched, because that
		/// spell's effects only resolve on impact. Idempotent, so the impact does not restart it.
		void ApplySpellCooldown();

		void ApplyAllEffects();
		/// Applies a single effect. Does not evaluate the effect's gating condition; ApplyAllEffects
		/// does that for every effect before the first one runs.
		void ApplyEffect(const proto::SpellEffect& effect);

		int32 CalculateEffectBasePoints(const proto::SpellEffect& effect);

		uint32 GetSpellPointsTotal(const proto::SpellEffect& effect, uint32 spellPower, uint32 bonusPct);

		void MeleeSpecialAttack(const proto::SpellEffect& effect, bool basepointsArePct);

	private:
		bool GetEffectTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets);
		void MarkAffectedTarget(GameObjectS& target);

		/// Evaluates the data-driven gating condition of a spell effect.
		/// @return true if the effect should be applied (no condition, or the
		///         condition evaluated true); false if the effect must be skipped.
		bool EvaluateEffectCondition(const proto::SpellEffect& effect);

	private:
		void InternalSpellEffectWeaponDamage(const proto::SpellEffect& effect, SpellSchool school);

	private:
		AuraContainer& GetOrCreateAuraContainer(GameUnitS& target);

	private:
		SpellCast& m_cast;
		const proto::SpellEntry& m_spell;
		SpellTargetMap m_target;
		bool m_hasFinished;
		Countdown m_countdown;
		Countdown m_impactCountdown;
		// m_postEffectCallbacks: callbacks pushed by ConsumeItem(delayed=true) and drained at
		// the end of ApplyAllEffects(). Accumulation-safe: the m_tookCastItem guard inside
		// removeItem prevents double-removal even if ConsumeItem is called twice.
		std::vector<std::function<void()>> m_postEffectCallbacks;
		scoped_connection m_onTargetDied;
		scoped_connection m_onTargetRemoved;
		float m_x, m_y, m_z;
		GameTime m_castTime;
		GameTime m_castEnd;
		bool m_isProc;
		GameTime m_projectileStart, m_projectileEnd;
		Vector3 m_projectileOrigin, m_projectileDest;
		std::unordered_set<uint64> m_affectedTargetGuids;
		std::vector<GameObjectS*> m_effectTargetsScratch;
		bool m_tookCastItem { false };
		bool m_tookReagents { false };
		bool m_delayedCast;
		bool m_cooldownStartedOnCastStart { false };
		/// Whether ApplySpellCooldown already ran for this cast, so a projectile landing later
		/// does not restart the cooldown the client was told about when the cast went off.
		bool m_spellCooldownApplied { false };
		GameTime m_cooldownStartedAtCastStartMs { 0 };
		bool m_globalCooldownTriggered { false };
		GameTime m_appliedGlobalCooldownMs { 0 };
		bool m_endNotified { false };
		/// Whether clients were sent ChannelStart for this cast and are still owed the matching
		/// ChannelUpdate(0). Only set between the ChannelStart send and the hand-over to
		/// ChannelingCastState, which owns the channel's end from there on.
		bool m_channelStartSent { false };
		/// Result of Activate(). CastOkay unless validation rejected the cast.
		SpellCastResult m_activationResult { spell_cast_result::CastOkay };
		/// The last failure passed to SendEndCast. Lets Activate() report why validation
		/// rejected the cast instead of a generic error.
		SpellCastResult m_endCastFailure { spell_cast_result::CastOkay };
		std::shared_ptr<SingleCastState> m_selfHold;

		void SendEndCast(SpellCastResult result);
		/// Sends ChannelUpdate(0) if clients were told a channel started and it has not been
		/// handed over to ChannelingCastState yet. Every path that ends such a cast must call it,
		/// or clients keep showing a channel the server has already dropped.
		void SendChannelEnded();
		void OnCastFinished();
		void OnTargetKilled(GameUnitS*);
		void OnTargetDespawned(GameObjectS&);
		void OnUserDamaged();
		void ExecuteMeleeAttack();

		std::unordered_map<uint64, std::unique_ptr<AuraContainer>> m_targetAuraContainers;
		uint64 m_itemGuid;
		/// The charged spell modifiers this cast is calculated with. Procs have those of the cast they belong to.
		std::shared_ptr<const CastSpellMods> m_spellMods;
		SpellCastContext m_context;
		SpellTargetResolver m_targetResolver;

	};
}
