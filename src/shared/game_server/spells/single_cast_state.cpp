// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "single_cast_state.h"

#include "game_server/ai/creature_facing.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/spells/charge_path.h"
#include "game_server/spells/no_cast_state.h"
#include "game_server/spells/spell_effects.h"
#include "game_server/spells/spell_interrupt_rules.h"
#include "game/id_mask.h"
#include "game_server/spells/trade_skill_cast_rules.h"
#include "game_server/spells/weapon_requirement.h"
#include "game_server/pets/pet_manager.h"

#include "base/utilities.h"
#include "game_server/world/world_instance.h"
#include "proto_data/project.h"

#include <algorithm>
#include <unordered_map>

namespace mmo
{
	namespace
	{
		/// True if the spell has an aura-applying effect of the given aura type.
		bool AppliesAuraType(const proto::SpellEntry& spell, const AuraType type)
		{
			for (const auto& effect : spell.effects())
			{
				const bool appliesAura = effect.type() == spell_effects::ApplyAura || effect.type() == spell_effects::ApplyAreaAura;
				if (appliesAura && effect.aura() == static_cast<uint32>(type))
				{
					return true;
				}
			}

			return false;
		}

		/// True if the spell has an effect that raises its own damage or heal proc events.
		bool DealsDamageOrHealing(const proto::SpellEntry& spell)
		{
			for (const auto& effect : spell.effects())
			{
				switch (effect.type())
				{
				case spell_effects::InstantKill:
				case spell_effects::SchoolDamage:
				case spell_effects::EnvironmentalDamage:
				case spell_effects::HealthLeech:
				case spell_effects::WeaponDamageNoSchool:
				case spell_effects::WeaponDamage:
				case spell_effects::WeaponPercentDamage:
				case spell_effects::Heal:
				case spell_effects::HealPct:
					return true;
				default:
					break;
				}
			}
			return false;
		}
	}

	SingleCastState::SingleCastState(SpellCast& cast, const proto::SpellEntry& spell, const SpellTargetMap& target, const GameTime castTime, const bool isProc, uint64 itemGuid, const SubSpellOrigin& origin)
		: m_cast(cast)
		, m_spell(spell)
		, m_target(target)
		, m_hasFinished(false)
		, m_countdown(cast.GetTimerQueue())
		, m_impactCountdown(cast.GetTimerQueue())
		, m_castTime(castTime)
		, m_castEnd(0)
		, m_isProc(isProc)
		, m_projectileStart(0)
		, m_projectileEnd(0)
		, m_delayedCast(false)
		, m_itemGuid(itemGuid)
		, m_context(cast, spell, m_target, origin.periodicTick)
		, m_targetResolver(m_context)
	{
		m_effectTargetsScratch.reserve(8);

		auto& executor = m_cast.GetExecuter();
		if (m_isProc)
		{
			// Procs resolve at once. A proc is not the caster's current state (SpellCast::StartCast),
			// so nothing could interrupt it, and a channeled one would hand itself over in place of
			// whatever the caster is actually doing.
			m_castTime = 0;
			m_spellMods = origin.mods ? origin.mods : std::make_shared<const CastSpellMods>();
		}
		else
		{
			m_spellMods = CastSpellMods::Note(executor, spell, m_castTime);
			GameUnitS::CastSpellModsScope spellModsScope(executor, m_spellMods);

			// Spell mods and the ModCastingSpeedPct multiplier.
			m_castTime = executor.ModifyCastTime(spell.id(), m_castTime);
		}

		const Vector3& location = executor.GetPosition();
		m_x = location.x;
		m_y = location.y;
		m_z = location.z;

		m_countdown.ended.connect([this]()
			{
				this->OnCastFinished();
			});
	}

	void SingleCastState::Activate()
	{
		m_selfHold = shared_from_this();

		const auto strongCaster = std::static_pointer_cast<GameUnitS>(m_cast.GetExecuter().shared_from_this());
		GameUnitS::CastSpellModsScope spellModsScope(*strongCaster, m_spellMods);

		if (!Validate())
		{
			// Name the caster and the spell: a creature whose rotation keeps failing validation
			// logs this on every cooldown, and a bare "Validation failed" gives no way to tell
			// which unit or which spell is responsible.
			auto& executer = m_cast.GetExecuter();
			ELOG("Spell cast validation failed: spell " << m_spell.id() << " [" << m_spell.name()
				<< "] cast by " << executer.GetName() << " " << log_hex_digit(executer.GetGuid())
				<< ": result " << static_cast<uint32>(m_endCastFailure));
			// Report the reason validation gave, so the caller can react to it: creature AI walks
			// towards a victim it lost line of sight to only when told so. Validation paths that
			// end without naming a reason still report a generic error.
			m_activationResult = (m_endCastFailure != spell_cast_result::CastOkay) ? m_endCastFailure : spell_cast_result::FailedError;
			m_hasFinished = true;
			NotifyCastEnded(false);
			return;
		}

		if (ShouldStartCooldownOnCastStart())
		{
			m_cooldownStartedAtCastStartMs = CalculateFinalCooldown();
			if (m_cooldownStartedAtCastStartMs > 0)
			{
				ApplyCooldown(m_cooldownStartedAtCastStartMs, m_spell.categorycooldown());
				m_cooldownStartedOnCastStart = true;
			}
		}

		// Trigger the global cooldown as soon as the cast begins. This covers both instant casts
		// (which finish immediately) and cast-time spells (where the GCD runs alongside the cast).
		const uint32 globalCooldownMs = static_cast<uint32>(TriggerGlobalCooldown());

		ConnectTargetSignals(ResolveUnitTarget());

		// Send SpellStart only after validation succeeds — avoids showing the cast bar for casts
		// that will immediately fail, which caused client-side flicker with the old constructor approach.
		if (m_context.GetWorldInstance() && !(m_spell.attributes(0) & spell_attributes::Passive) && !m_isProc && m_castTime > 0)
		{
			const uint64 casterId = m_cast.GetExecuter().GetGuid();
			// Determine the cooldown duration to communicate to the client at cast start.
			// For StartOnCastStart spells the cooldown is already ticking on the server, so send the raw duration.
			// For all other spells with a cooldown, send castTime + finalCooldown as a display preview: it starts
			// now and expires at exactly the same moment the post-cast cooldown will expire, so the UI shows the
			// spell's own sweep the whole time without a jarring GCD-then-swap visual glitch.
			uint32 startCooldownMs = 0;
			if (ShouldStartCooldownOnCastStart())
			{
				startCooldownMs = static_cast<uint32>(CalculateFinalCooldown());
			}
			else if ((m_spell.attributes(0) & spell_attributes::DisabledWhileActive) == 0)
			{
				// "Disabled While Active" spells preview no cooldown at cast start - their cooldown
				// only starts once the resulting aura fades (sent later via a SpellCooldown packet).
				const GameTime finalCd = CalculateFinalCooldown();
				if (finalCd > 0)
				{
					startCooldownMs = static_cast<uint32>(m_castTime + finalCd);
				}
			}
			m_context.SendPacketFromCaster(
				[casterId, startCooldownMs, globalCooldownMs, this](game::OutgoingPacket& out_packet)
				{
					out_packet.Start(game::realm_client_packet::SpellStart);
					out_packet
						<< io::write_packed_guid(casterId)
						<< io::write<uint32>(m_spell.id())
						<< io::write<GameTime>(m_castTime)
						<< m_target
						<< io::write<uint32>(startCooldownMs)
						<< io::write<uint32>(globalCooldownMs);
					out_packet.Finish();
				});
		}

		if (m_castTime > 0)
		{
			m_castEnd = GetAsyncTimeMs() + m_castTime;
			m_countdown.SetEnd(m_castEnd);

			// For channeled spells, apply effects immediately when the channel starts
			if (m_spell.attributes(0) & spell_attributes::Channeled)
			{
				// Before anything is paid, see OnCastFinished.
				if (!ConsumeItem())
				{
					// Unlike the two below, ConsumeItem reports nothing itself, and SpellStart already
					// put up a cast bar.
					m_countdown.Cancel();
					m_hasFinished = true;
					SendEndCast(spell_cast_result::FailedError);
					return;
				}

				// Pay for the channel before announcing it. ChannelStart used to go out first, so a
				// channel that could not be paid for was announced and then dropped with nothing but a
				// SpellFailure, and clients kept showing it: only ChannelUpdate(0) ends a channel there.
				if (!ConsumePower())
				{
					m_countdown.Cancel();
					NotifyCastEnded(false);
					return;
				}

				if (!ConsumeReagents())
				{
					m_countdown.Cancel();
					m_hasFinished = true;
					NotifyCastEnded(false);
					return;
				}

				// Keep *this* alive to the end: the effects below can stop or abandon this cast (the
				// target dies, the caster despawns), which swaps it out of the SpellCast.
				auto strongThis = shared_from_this();

				if (m_context.GetWorldInstance())
				{
					const uint64 casterId = m_cast.GetExecuter().GetGuid();
					m_context.SendPacketFromCaster(
						[casterId, this](game::OutgoingPacket& out_packet)
						{
							out_packet.Start(game::realm_client_packet::ChannelStart);
							out_packet
								<< io::write_packed_guid(casterId)
								<< io::write<uint32>(m_spell.id())
								<< io::write<int32>(m_castTime);
							out_packet.Finish();
						}
					);
					m_channelStartSent = true;
				}

				// Send SpellGo packet without ending the cast (channel continues)
				auto& executer = m_cast.GetExecuter();
				auto* world = m_context.GetWorldInstance();
				if (world && !(m_spell.attributes(0) & spell_attributes::Passive))
				{
					const uint64 chanCasterId = executer.GetGuid();
					const uint32 chanSpellId = m_spell.id();
					SpellTargetMap targetMap = m_target;
					if (targetMap.GetTargetMap() == spell_cast_target_flags::Self)
					{
						targetMap.SetTargetMap(spell_cast_target_flags::Unit);
						targetMap.SetUnitTarget(executer.GetGuid());
					}

					const GameTime cooldownMs = m_cooldownStartedOnCastStart ? 0 : CalculateFinalCooldown();

					// Channeled spells have a cast time, so the global cooldown was already sent
					// to the client via SpellStart. Avoid re-applying it here.
					m_context.SendPacketFromCaster(
						[chanCasterId, chanSpellId, &targetMap, cooldownMs](game::OutgoingPacket& out_packet)
						{
							out_packet.Start(game::realm_client_packet::SpellGo);
							out_packet
								<< io::write_packed_guid(chanCasterId)
								<< io::write<uint32>(chanSpellId)
								<< io::write<GameTime>(GetAsyncTimeMs())
								<< targetMap
								<< io::write<uint32>(cooldownMs)
								<< io::write<uint32>(0);
							out_packet.Finish();
						});
				}

				// The channel has gone off (SpellGo sent). Break any Cast-interrupt auras (e.g. Stealth)
				// now, before the channel's effects are applied, so the victim can already see the caster
				// when it enters combat. Procs are not deliberate casts and must not trigger this.
				if (!m_isProc)
				{
					m_cast.GetExecuter().RemoveCastInterruptAuras(m_spell);
					m_spellMods->UseCharges();
				}

				ApplyAllEffects();
				if (m_hasFinished)
				{
					// Stopped or abandoned while the effects ran, which already ended the channel at
					// the clients. Handing over now would resurrect it in place of the NoCastState.
					return;
				}

				m_cast.GetExecuter().RaiseTrigger(trigger_event::OnSpellCast, { m_spell.id() }, &m_cast.GetExecuter());
				if (m_hasFinished)
				{
					return;
				}

				// Transition to ChannelingCastState, which owns the countdown, the channel's end
				// (ChannelUpdate(0)) and the target subscriptions from here on. This state retires
				// completely: its target connections call back into *this*, and a target dying
				// mid-channel used to stop this stale state instead - a SpellFailure with no
				// ChannelUpdate(0), and the live channel swapped out without being ended.
				m_channelStartSent = false;
				m_hasFinished = true;
				m_endNotified = true;
				m_countdown.Cancel();
				m_onTargetDied.disconnect();
				m_onTargetRemoved.disconnect();

				const GameTime remaining = m_castEnd - GetAsyncTimeMs();
				m_cast.SetState(std::make_shared<ChannelingCastState>(
					m_cast, m_spell,
					m_context,
					remaining > 0 ? remaining : 0,
					ResolveUnitTarget()));

				// strongThis drops on return and with it the last reference.
				m_selfHold.reset();
				return;
			}
		}
		else
		{
			OnCastFinished();
		}
	}

	SpellCastResult SingleCastState::StartCast(SpellCast& cast, const proto::SpellEntry& spell, const SpellTargetMap& target, const GameTime castTime, const bool doReplacePreviousCast, uint64 itemGuid)
	{
		if (!m_hasFinished && !doReplacePreviousCast)
		{
			return spell_cast_result::FailedSpellInProgress;
		}

		FinishChanneling();

		return CastSpell(
			cast,
			spell,
			target,
			castTime,
			itemGuid);
	}

	void SingleCastState::StopCast(SpellInterruptFlags reason, const GameTime interruptCooldown)
	{
		// Nothing to cancel
		if (m_hasFinished)
		{
			return;
		}

		// Check whether the spell can be interrupted by this action.
		// "Any" always interrupts. Interrupt effects (kick / counterspell) interrupt
		// every cast in progress regardless of the victim spell's interrupt flags - it
		// must work against any spell casting unit, not just those that opted in.
		// All other passive reasons (movement, auto attack, damage) only interrupt the
		// cast if the spell explicitly opted in via its interrupt flags.
		if (reason != spell_interrupt_flags::Any &&
			reason != spell_interrupt_flags::Interrupt &&
			(m_spell.interruptflags() & reason) == 0)
		{
			return;
		}

		if (reason == spell_interrupt_flags::Interrupt && IsUninterruptible(m_spell))
		{
			return;
		}

		SpellCastResult result = spell_cast_result::FailedBadTargets;
		switch(reason)
		{
		case spell_interrupt_flags::Interrupt:
		case spell_interrupt_flags::Damage:
		case spell_interrupt_flags::AutoAttack:
			result = spell_cast_result::FailedInterrupted;
			break;
		case spell_interrupt_flags::Movement:
			result = spell_cast_result::FailedMoving;
			break;
		}

		m_countdown.Cancel();
		m_hasFinished = true;

		// An interrupt puts the spell on cooldown and locks its whole school. It deliberately does
		// not use the spell's category cooldown: most spells have category 0, so that locked out
		// nearly every spell of the target instead of just the interrupted school.
		if (interruptCooldown)
		{
			m_cast.GetExecuter().SetCooldown(m_spell.id(), interruptCooldown);
			m_cast.GetExecuter().LockSpellSchool(m_spell.spellschool(), interruptCooldown);
		}

		// Notify client that the cast was cancelled. SendEndCast sends SpellFailure and
		// calls NotifyCastEnded (idempotent). This must happen before SetState so the
		// world instance and context are still reachable from this SingleCastState.
		SendEndCast(result);
		SendChannelEnded();

		// A proc is not the current state, so whatever is installed there is someone else's.
		if (m_isProc)
		{
			return;
		}

		// Keep *this* alive across SetState: SetState activates the new NoCastState
		// which may drop the last external reference to this SingleCastState.
		auto strongThis = shared_from_this();
		m_cast.SetState(std::make_shared<NoCastState>());
	}

	void SingleCastState::AbandonCast()
	{
		// Releasing m_selfHold may drop the last reference to this state, so keep it alive until
		// the method returns.
		auto strongThis = shared_from_this();

		m_hasFinished = true;

		// Suppress any later NotifyCastEnded: the ended signal would run handlers belonging to a
		// caster that is on its way out.
		m_endNotified = true;

		// The despawn broadcast follows this hook, and a client may outlive it: the caster can
		// merely be leaving this instance.
		SendChannelEnded();

		m_countdown.Cancel();
		m_impactCountdown.Cancel();

		// These are subscriptions to the *target*, owned by this state rather than by the caster,
		// and they are what let an abandoned cast be reached again long after its caster died.
		m_onTargetDied.disconnect();
		m_onTargetRemoved.disconnect();

		m_selfHold.reset();
	}

	void SingleCastState::OnUserStartsMoving()
	{
		if (m_hasFinished)
		{
			return;
		}

		// Interrupt spell cast if moving
		const Vector3 location = m_cast.GetExecuter().GetPosition();
		if (location.x != m_x || location.y != m_y || location.z != m_z)
		{
			StopCast(spell_interrupt_flags::Movement);
		}
	}

	void SingleCastState::FinishChanneling()
	{
		// No-op: FinishChanneling is now owned by ChannelingCastState after transition.
	}

	bool SingleCastState::Validate()
	{
		// Risky: Is this really good?
		if (m_isProc)
		{
			return true;
		}

		if (!ValidatePlayerRequirements())
		{
			return false;
		}

		if (!ValidateCasterRequirements())
		{
			return false;
		}

		return ValidateTargetRequirements(ResolveUnitTarget());
	}

	bool SingleCastState::ValidatePlayerRequirements()
	{
		GamePlayerS* playerCaster = m_context.GetPlayerExecutor();
		if (!playerCaster)
		{
			return true;
		}

		if (m_spell.racemask() != 0 && !(m_spell.racemask() & IdMaskBit(playerCaster->GetRaceEntry()->id())))
		{
			SendEndCast(spell_cast_result::FailedError);
			return false;
		}

		if (m_spell.classmask() != 0 && !(m_spell.classmask() & IdMaskBit(playerCaster->GetClassEntry()->id())))
		{
			SendEndCast(spell_cast_result::FailedError);
			return false;
		}

		for (const auto& reagent : m_spell.reagents())
		{
			if (playerCaster->GetInventory().GetItemCount(reagent.item()) < reagent.count())
			{
				WLOG("Not enough items in inventory!");
				SendEndCast(spell_cast_result::FailedReagents);
				return false;
			}
		}

		if (const SpellCastResult skillResult = CheckTradeSkillRequirement(m_spell, playerCaster->GetTradeSkills()); skillResult != spell_cast_result::CastOkay)
		{
			SendEndCast(skillResult);
			return false;
		}

		if (!ValidateWeaponRequirement(*playerCaster))
		{
			return false;
		}

		if (const SpellCastResult spaceResult = CheckCreateItemSpace(m_spell, playerCaster->GetProject(), playerCaster->GetInventory()); spaceResult != spell_cast_result::CastOkay)
		{
			SendEndCast(spaceResult);
			return false;
		}

		return true;
	}

	bool SingleCastState::ValidateWeaponRequirement(GamePlayerS& playerCaster)
	{
		if (!(m_spell.attributes(0) & spell_attributes::Passive) && HasWeaponRequirement(m_spell) && !playerCaster.MeetsWeaponRequirement(m_spell))
		{
			SendEndCast(spell_cast_result::FailedEquippedItemRequirement);
			return false;
		}

		return true;
	}

	bool SingleCastState::ValidateCasterRequirements()
	{
		if (m_spell.spelllevel() > 1 && static_cast<int32>(m_cast.GetExecuter().GetLevel()) < m_spell.spelllevel())
		{
			SendEndCast(spell_cast_result::FailedLevelRequirement);
			return false;
		}

		if (!m_cast.GetExecuter().IsAlive() && !HasAttributes(0, spell_attributes::CastableWhileDead))
		{
			SendEndCast(spell_cast_result::FailedCasterDead);
			return false;
		}

		if (m_cast.GetExecuter().IsStunned() && !(m_spell.attributes_size() >= 2 && (m_spell.attributes(1) & spell_attributes_b::UsableWhileStunned)))
		{
			SendEndCast(spell_cast_result::FailedInterrupted);
			return false;
		}

		if (m_cast.GetExecuter().IsSleeping() && !(m_spell.attributes_size() >= 2 && (m_spell.attributes(1) & spell_attributes_b::UsableWhileSleeping)))
		{
			SendEndCast(spell_cast_result::FailedInterrupted);
			return false;
		}

		if (m_cast.GetExecuter().IsFeared() && !(m_spell.attributes_size() >= 2 && (m_spell.attributes(1) & spell_attributes_b::UsableWhileFeared)))
		{
			SendEndCast(spell_cast_result::FailedInterrupted);
			return false;
		}

		if (HasAttributes(0, spell_attributes::DaytimeOnly) && !HasAttributes(0, spell_attributes::NightOnly))
		{
			// TODO
		}

		if (HasAttributes(0, spell_attributes::NightOnly) && !HasAttributes(0, spell_attributes::DaytimeOnly))
		{
			// TODO
		}

		if (HasAttributes(0, spell_attributes::IndoorOnly) && !HasAttributes(0, spell_attributes::OutdoorOnly))
		{
			// TODO: Check whether we are indoor. For now, caster is always considered to be outdoor
			SendEndCast(spell_cast_result::FailedOnlyIndoors);
			return false;
		}

		if (HasAttributes(0, spell_attributes::OutdoorOnly) && !HasAttributes(0, spell_attributes::IndoorOnly))
		{
			// TODO: Check whether we are indoor. For now, caster is always considered to be outdoor
		}

		if (HasAttributes(0, spell_attributes::OnlyStealthed) && !m_cast.GetExecuter().HasAuraEffect(aura_type::ModStealth))
		{
			SendEndCast(spell_cast_result::FailedOnlyStealthed);
			return false;
		}

		if (HasAttributes(0, spell_attributes::NotInCombat) && m_cast.GetExecuter().IsInCombat())
		{
			SendEndCast(spell_cast_result::FailedAffectingCombat);
			return false;
		}

		// A spell that drains Vigor (Dash) needs Vigor left. Without this check it could be cast at
		// 0 and give a speed burst until the exhaustion timer removes it again.
		if (const GamePlayerS* player = m_context.GetPlayerExecutor(); player && AppliesAuraType(m_spell, aura_type::DrainVigor) && player->GetVigor().IsEmpty(GetAsyncTimeMs()))
		{
			SendEndCast(spell_cast_result::FailedNotReady);
			return false;
		}

		if (const SpellCastResult petResult = CheckSummonPetLimit(m_spell, m_cast.GetExecuter()); petResult != spell_cast_result::CastOkay)
		{
			SendEndCast(petResult);
			return false;
		}

		// A spell aimed at the caster's pet needs a living, summoned persistent pet.
		if (const SpellCastResult petResult = CheckPetTargetEffects(m_spell, m_cast.GetExecuter()); petResult != spell_cast_result::CastOkay)
		{
			SendEndCast(petResult);
			return false;
		}

		// A persistent pet summon, grant or revive that is bound to fail must not spend the cast.
		if (const GamePlayerS* player = m_context.GetPlayerExecutor())
		{
			if (const SpellCastResult petResult = CheckPersistentPetEffects(m_spell, *player); petResult != spell_cast_result::CastOkay)
			{
				SendEndCast(petResult);
				return false;
			}
		}

		return true;
	}

	bool SingleCastState::ValidateTargetRequirements(GameUnitS* unitTarget)
	{
		if (unitTarget != nullptr)
		{
			// A spell that reduces a unit's health may only be aimed at something the caster is not
			// friendly with. Nothing checked this before: StartAttack refuses to swing at a friendly
			// unit, and the target resolver filters by hostility when it picks targets itself, but a
			// directly named unit target went through unexamined. Players and bots alike could burn
			// down their own faction's guards, who took the damage without ever entering combat.
			if (unitTarget != &m_cast.GetExecuter()
				&& proto::SpellIsHarmful(m_spell)
				&& m_cast.GetExecuter().UnitIsFriendly(*unitTarget))
			{
				SendEndCast(spell_cast_result::FailedBadTargets);
				return false;
			}

			// A unit someone has claimed (PreventAuraApplication) takes no further auras from
			// anyone but itself: the cast fails instead of overwriting the claim. A quest item
			// that makes a creature follow its user marks it this way, so a second use cannot
			// hand the creature - and the progress it carries - to whoever used the item last.
			if (unitTarget != &m_cast.GetExecuter()
				&& SpellHasEffect(m_spell, spell_effects::ApplyAura)
				&& unitTarget->HasAuraEffect(aura_type::PreventAuraApplication))
			{
				SendEndCast(spell_cast_result::FailedBadTargets);
				return false;
			}

			// Creatures (NPCs and pets) turn to what they cast at, unless crowd control holds them. This
			// runs again when the cast finishes, so a target that walked past the caster during the
			// cast no longer throws the finished cast away. Players have to face their target themselves.
			GameUnitS& executer = m_cast.GetExecuter();
			if ((m_spell.facing() & spell_facing_flags::TargetInFront) != 0
				&& unitTarget != &executer
				&& !executer.IsPlayer()
				&& !executer.IsFacingTowards(*unitTarget)
				&& CanTurnToFaceTarget(executer))
			{
				executer.SetFacing(executer.GetAngle(*unitTarget));
			}

			if ((m_spell.facing() & spell_facing_flags::TargetInFront) != 0 && !executer.IsFacingTowards(*unitTarget))
			{
				SendEndCast(spell_cast_result::FailedUnitNotInfront);
				return false;
			}

			if ((m_spell.facing() & spell_facing_flags::BehindTarget) != 0 && !unitTarget->IsFacingAwayFrom(m_cast.GetExecuter()))
			{
				SendEndCast(spell_cast_result::FailedUnitNotBehind);
				return false;
			}
		}

		GamePlayerS* player = m_context.GetPlayerExecutor();

		// A target that cannot be tamed fails a tame spell before it is spent. Checked again when the
		// cast finishes: someone else may have tamed the creature in the meantime.
		if (unitTarget && player)
		{
			if (const SpellCastResult tameResult = CheckTameTarget(m_spell, *player, *unitTarget); tameResult != spell_cast_result::CastOkay)
			{
				SendEndCast(tameResult);
				return false;
			}
		}

		if ((unitTarget || m_target.GetTargetMap() == spell_cast_target_flags::Self) && m_itemGuid && player)
		{
			GameUnitS* target = unitTarget ? unitTarget : &m_cast.GetExecuter();
			ASSERT(target);

			auto& inv = player->GetInventory();

			if (uint16 itemSlot; inv.FindItemByGUID(m_itemGuid, itemSlot))
			{
				const auto item = inv.GetItemAtSlot(itemSlot);
				ASSERT(item);

				if (SpellHasEffect(m_spell, spell_effects::Heal) && target->GetHealth() >= target->GetMaxHealth())
				{
					SendEndCast(spell_cast_result::FailedAlreadyAtFullHealth);
					return false;
				}

				if ((SpellHasEffect(m_spell, spell_effects::Energize) || SpellHasEffect(m_spell, spell_effects::EnergizePct)) &&
					target->GetPower() >= target->GetMaxPower())
				{
					SendEndCast(spell_cast_result::FailedAlreadyAtFullPower);
					return false;
				}
			}
		}

		if (unitTarget && !unitTarget->IsAlive() && !HasAttributes(0, spell_attributes::CanTargetDead))
		{
			SendEndCast(spell_cast_result::FailedTargetNotDead);
			return false;
		}

		// Spells flagged "Can Only Target Players" must never affect NPCs / creatures.
		// The client blocks the attempt early, but we re-validate here — never trust the client.
		if (unitTarget && m_spell.attributes_size() >= 2 &&
			(m_spell.attributes(1) & spell_attributes_b::CanOnlyTargetPlayers) != 0 &&
			!unitTarget->IsPlayer())
		{
			SendEndCast(spell_cast_result::FailedBadTargets);
			return false;
		}

		// Revive spells can only be cast on a dead target. Reject living targets both at cast
		// start and at cast finish (this method runs in both paths) before any cost is consumed.
		// (FailedBadTargets -> "Invalid target."; FailedTargetNotDead's text means the opposite.)
		if (unitTarget && unitTarget->IsAlive() &&
			(SpellHasEffect(m_spell, spell_effects::Revive) || SpellHasEffect(m_spell, spell_effects::RevivePct)))
		{
			SendEndCast(spell_cast_result::FailedBadTargets);
			return false;
		}

		if (unitTarget && m_spell.has_rangetype())
		{
			const proto::RangeType* rangeType = unitTarget->GetProject().ranges.getById(m_spell.rangetype());
			if (rangeType && rangeType->range() > 0.0f)
			{
				float range = rangeType->range();
				m_cast.GetExecuter().ApplySpellMod(spell_mod_op::Range, m_spell.id(), range);

				if (m_cast.GetExecuter().GetSquaredDistanceTo(unitTarget->GetPosition(), true) > range * range)
				{
					SendEndCast(spell_cast_result::FailedOutOfRange);
					return false;
				}
			}
		}

		// World object targets (gather nodes, chests, doors) are not units, so the range check
		// above never saw them: an Open cast could be started and finished from any distance.
		// Using the object then runs into the interaction path, which refuses anything beyond
		// the interaction distance (GameUnitS::GetInteractionDistance) without telling the
		// client - the five second gather cast completed and quietly did nothing. The castable
		// range is therefore the spell's range capped by the interaction distance, so the cast
		// and the interaction that follows it agree on what is within reach. The interaction
		// distance covers the Open family's range (see LootDistance), so the cap only bites for
		// spells reaching further than a player may interact at.
		if (m_target.HasGOTarget())
		{
			GameObjectS* objectTarget = m_context.FindObjectByGuid(m_target.GetGOTarget());
			if (objectTarget && objectTarget->IsWorldObject())
			{
				float range = m_cast.GetExecuter().GetInteractionDistance();

				if (m_spell.has_rangetype())
				{
					const proto::RangeType* rangeType = m_cast.GetExecuter().GetProject().ranges.getById(m_spell.rangetype());
					if (rangeType && rangeType->range() > 0.0f)
					{
						float spellRange = rangeType->range();
						m_cast.GetExecuter().ApplySpellMod(spell_mod_op::Range, m_spell.id(), spellRange);
						range = std::min(range, spellRange);
					}
				}

				if (m_cast.GetExecuter().GetSquaredDistanceTo(objectTarget->GetPosition(), true) > range * range)
				{
					SendEndCast(spell_cast_result::FailedOutOfRange);
					return false;
				}
			}
		}

		// Line of sight check — skipped for self-targeted spells, passive spells,
		// and spells that explicitly carry the IgnoreLineOfSight attribute.
		const bool targetIsSelf = (unitTarget == &m_cast.GetExecuter());
		const bool isPassive    = (m_spell.attributes(0) & spell_attributes::Passive) != 0;
		const bool ignoresLos   = m_spell.attributes_size() >= 2 &&
		                          (m_spell.attributes(1) & spell_attributes_b::IgnoreLineOfSight) != 0;

		if (unitTarget && !targetIsSelf && !isPassive && !ignoresLos)
		{
			if (const WorldInstance* world = m_context.GetWorldInstance())
			{
				MapData* mapData = world->GetMapData();
				if (mapData && !mapData->IsInLineOfSight(m_cast.GetExecuter().GetPosition(),
				                                         unitTarget->GetPosition()))
				{
					SendEndCast(spell_cast_result::FailedLineOfSight);
					return false;
				}
			}
		}

		// A charge runs along the nav mesh. With the target behind a fence the way there can be many
		// times the spell range, so the cast fails instead of sending the caster on a long detour.
		if (unitTarget && !targetIsSelf && SpellHasEffect(m_spell, spell_effects::Charge))
		{
			float range = 0.0f;
			if (m_spell.has_rangetype())
			{
				const proto::RangeType* rangeType = unitTarget->GetProject().ranges.getById(m_spell.rangetype());
				if (rangeType && rangeType->range() > 0.0f)
				{
					range = rangeType->range();
					m_cast.GetExecuter().ApplySpellMod(spell_mod_op::Range, m_spell.id(), range);
				}
			}

			if (!HasChargePath(m_cast.GetExecuter(), *unitTarget, range))
			{
				SendEndCast(spell_cast_result::FailedNoPath);
				return false;
			}
		}

		return true;
	}

	std::shared_ptr<GameUnitS> SingleCastState::GetEffectUnitTarget(const proto::SpellEffect& effect)
	{
		return m_targetResolver.ResolveEffectUnitTarget(effect);
	}

	bool SingleCastState::ConsumeItem(bool delayed)
	{
		if (m_tookCastItem && delayed)
		{
			return true;
		}
		
		GamePlayerS* character = m_context.GetPlayerExecutor();
		if (m_itemGuid != 0 && character)
		{
			auto& inv = character->GetInventory();

			uint16 itemSlot = 0;
			if (!inv.FindItemByGUID(m_itemGuid, itemSlot))
			{
				return false;
			}

			// Sold while casting: it is no longer the player's to use up.
			if (InventorySlot::FromAbsolute(itemSlot).IsBuyBack())
			{
				return false;
			}

			auto item = inv.GetItemAtSlot(itemSlot);
			if (!item)
			{
				return false;
			}

			auto removeItem = [this, entry = &item->GetEntry()]()
			{
				if (m_tookCastItem)
				{
					return;
				}

				// Re-look up the player and inventory here: the lambda may fire after ConsumeItem()
				// has returned, so capturing &inv by reference would be a dangling reference.
				GamePlayerS* owner = m_context.GetPlayerExecutor();
				if (!owner)
				{
					return;
				}

				auto& inv = owner->GetInventory();

				// The item may have moved to another slot since the cast went off. Never remove by the
				// old slot: something else can lie there by now. If its stack was merged into another
				// one, the item is taken from there.
				uint16 currentSlot = 0;
				const bool found = inv.FindItemByGUID(m_itemGuid, currentSlot) && !InventorySlot::FromAbsolute(currentSlot).IsBuyBack();
				auto result = found ? inv.RemoveItem(currentSlot, 1) : inv.RemoveItems(*entry, 1);
				if (result != inventory_change_failure::Okay)
				{
					//inv.GetOwner().InventoryChangeFailure(result, item.get(), nullptr);
				}
				else
				{
					m_tookCastItem = true;
				}
			};

			for (auto& spell : item->GetEntry().spells())
			{
				// OnUse spell cast
				if (spell.spell() == m_spell.id() &&
					(spell.trigger() == item_spell_trigger::OnUse))
				{
					// Item is removed on use
					if (spell.charges() == static_cast<uint32>(-1))
					{
						if (delayed)
						{
							m_postEffectCallbacks.push_back(removeItem);
						}
						else
						{
							removeItem();
						}
					}
					break;
				}
			}
		}

		return true;
	}

	bool SingleCastState::ConsumeReagents(bool delayed)
	{
		// Nothing to consume when proccing
		if (m_isProc)
		{
			return true;
		}

		if (m_tookReagents && delayed)
		{
			return true;
		}
		
		if (GamePlayerS* character = m_context.GetPlayerExecutor())
		{
			for (const auto& reagent : m_spell.reagents())
			{
				if (character->GetInventory().GetItemCount(reagent.item()) < reagent.count())
				{
					WLOG("Not enough items in inventory!");
					SendEndCast(spell_cast_result::FailedReagents);
					return false;
				}
			}

			// Now consume all reagents
			for (const auto& reagent : m_spell.reagents())
			{
				const auto* item = character->GetProject().items.getById(reagent.item());
				if (!item)
				{
					SendEndCast(spell_cast_result::FailedReagents);
					return false;
				}

				auto result = character->GetInventory().RemoveItems(*item, reagent.count());
				if (result != inventory_change_failure::Okay)
				{
					ELOG("Could not consume reagents: " << result);
					SendEndCast(spell_cast_result::FailedReagents);
					return false;
				}
			}
		}

		m_tookReagents = true;
		return true;
	}

	bool SingleCastState::ConsumePower()
	{
		// Nothing to consume when proccing
		if (m_isProc)
		{
			return true;
		}

		const int32 totalCost = m_cast.CalculatePowerCost(m_spell);
		if (totalCost > 0)
		{
			// Regeneration is continuous: count everything regenerated up to this moment, so a
			// cast the client (which predicts regeneration) allows is not refused for waiting on
			// the next regeneration sync.
			m_cast.GetExecuter().SettleRegeneration();

			if (m_spell.powertype() == power_type::Health)
			{
				uint32 currentHealth = m_cast.GetExecuter().Get<uint32>(object_fields::Health);
				if (totalCost > 0 && currentHealth < static_cast<uint32>(totalCost))
				{
					SendEndCast(spell_cast_result::FailedNoPower);
					m_hasFinished = true;
					return false;
				}

				currentHealth -= totalCost;
				m_cast.GetExecuter().Set<uint32>(object_fields::Health, currentHealth);
			}
			else
			{
				int32 currentPower = m_cast.GetExecuter().Get<uint32>(object_fields::Mana + m_spell.powertype());
				if (totalCost > 0 && currentPower < totalCost)
				{
					SendEndCast(spell_cast_result::FailedNoPower);
					m_hasFinished = true;
					return false;
				}

				currentPower -= totalCost;
				m_cast.GetExecuter().Set<uint32>(object_fields::Mana + m_spell.powertype(), currentPower);

				// Mana has been used, modify mana regeneration counter
				if (m_spell.powertype() == power_type::Mana)
				{
					m_cast.GetExecuter().NotifyManaUsed();
				}
			}
		}

		return true;
	}

	auto SingleCastState::ApplyCooldown(const GameTime cooldownTimeMs, const GameTime categoryCooldownTimeMs) -> void
	{
		if (cooldownTimeMs > 0)
		{
			m_cast.GetExecuter().SetCooldown(m_spell.id(), cooldownTimeMs);
		}

		if (categoryCooldownTimeMs > 0)
		{
			m_cast.GetExecuter().SetSpellCategoryCooldown(m_spell.category(), categoryCooldownTimeMs);
		}
	}

	bool SingleCastState::ShouldStartCooldownOnCastStart() const
	{
		return !m_isProc
			&& m_castTime > 0
			&& (m_spell.cooldownflags() & spell_cooldown_flags::StartOnCastStart) != 0;
	}

	bool SingleCastState::IsAffectedByGlobalCooldown() const
	{
		// Procs/triggered casts never trigger or respect the global cooldown. Every other spell
		// is affected unless it is explicitly flagged to opt out.
		return !m_isProc
			&& (m_spell.cooldownflags() & spell_cooldown_flags::NoGlobalCooldown) == 0;
	}

	GameTime SingleCastState::TriggerGlobalCooldown()
	{
		if (m_globalCooldownTriggered || !IsAffectedByGlobalCooldown())
		{
			return 0;
		}

		const GameTime gcd = m_cast.GetExecuter().GetGlobalCooldownDuration();
		if (gcd > 0)
		{
			m_cast.GetExecuter().SetGlobalCooldown(gcd);
		}

		m_globalCooldownTriggered = true;
		m_appliedGlobalCooldownMs = gcd;
		return gcd;
	}

	void SingleCastState::NotifyCastEnded(bool succeeded)
	{
		if (m_endNotified)
		{
			return;
		}

		m_endNotified = true;

		// SpellCast::ended reports the end of what the caster is doing. A proc never occupied the
		// caster, and its end fired in the middle of a cast or channel tells the caster's listeners
		// that one is over: the swing timer resumes, creature AI stops waiting for its cast.
		if (!m_isProc)
		{
			m_cast.ended(succeeded);
		}

		m_selfHold.reset();
	}


	GameUnitS* SingleCastState::ResolveUnitTarget() const
	{
		return m_targetResolver.ResolveUnitTarget();
	}

	void SingleCastState::ConnectTargetSignals(GameUnitS* unitTarget)
	{
		if (!unitTarget)
		{
			return;
		}

		m_onTargetDied = unitTarget->killed.connect(this, &SingleCastState::OnTargetKilled);
		m_onTargetRemoved = unitTarget->despawned.connect(this, &SingleCastState::OnTargetDespawned);
	}

	GameTime SingleCastState::CalculateFinalCooldown() const
	{
		// No cooldown for procs
		if (m_isProc)
		{
			return 0;
		}

		const uint64 spellCatCD = m_spell.categorycooldown();
		const uint64 spellCD = m_spell.cooldown();

		GameTime finalCD = spellCD;
		if (finalCD == 0)
		{
			finalCD = spellCatCD;
		}

		if (finalCD)
		{
			// Modify spell cooldown by spell mods
			m_cast.GetExecuter().ApplySpellMod(spell_mod_op::Cooldown, m_spell.id(), finalCD);
		}

		return finalCD;
	}

	void SingleCastState::ApplySpellCooldown()
	{
		if (m_spellCooldownApplied)
		{
			return;
		}
		m_spellCooldownApplied = true;

		// "Disabled While Active" spells (e.g. Stealth) do not start their cooldown when cast - the
		// cooldown only begins once the aura they place on the caster fades (handled in
		// AuraContainer::SetApplied / GameUnitS::StartDeferredSpellCooldown). Skip the normal cooldown
		// here for such spells; a fallback in ApplyAllEffects still applies it immediately if no aura
		// was gained.
		if ((m_spell.attributes(0) & spell_attributes::DisabledWhileActive) != 0)
		{
			return;
		}

		// Add spell cooldown if any - unless it was already started at cast start.
		if (const GameTime finalCD = CalculateFinalCooldown(); finalCD && !m_cooldownStartedOnCastStart)
		{
			ApplyCooldown(finalCD, m_spell.categorycooldown());
		}
	}

	void SingleCastState::ApplyAllEffects()
	{
		const bool disabledWhileActive = (m_spell.attributes(0) & spell_attributes::DisabledWhileActive) != 0;
		const GameTime finalCD = CalculateFinalCooldown();

		// Idempotent: a spell with a travel speed already started its cooldown when its projectile
		// was launched, which is the moment its SpellGo announced to the client.
		ApplySpellCooldown();

		// Make sure that the executer exists after all effects have been executed
		auto strongCaster = std::static_pointer_cast<GameUnitS>(m_cast.GetExecuter().shared_from_this());

		// A projectile lands outside of the scope of its cast.
		GameUnitS::CastSpellModsScope spellModsScope(*strongCaster, m_spellMods);

		// Procs flagged ProcOncePerCast roll once per cast rather than once per target hit.
		GameUnitS::CastSerialScope castSerialScope(*strongCaster);

		if (!m_delayedCast)
		{
			// Evaluate every effect's gating condition up front, against the state the targets
			// were in when the spell hit. An earlier effect can change that state - Ice Lance's
			// first damage effect breaks the Frost Nova root its second effect is conditioned on.
			std::vector<bool> conditionsMet;
			conditionsMet.reserve(m_spell.effects_size());
			for (int index = 0; index < m_spell.effects_size(); ++index)
			{
				conditionsMet.push_back(EvaluateEffectCondition(m_spell.effects(index)));
			}

			for (int index = 0; index < m_spell.effects_size(); ++index)
			{
				if (conditionsMet[index])
				{
					ApplyEffect(m_spell.effects(index));
				}
			}
			m_delayedCast = true;
		}
		
		// Apply aura containers to their respective owners. Lookup by GUID so stale raw
		// pointers from units that died during effect processing are handled gracefully.
		for (auto& [targetGuid, auraContainer] : m_targetAuraContainers)
		{
			GameUnitS* targetUnit = m_context.FindUnitByGuid(targetGuid);
			if (targetUnit)
			{
				targetUnit->ApplyAura(std::move(auraContainer));
			}
		}

		ASSERT(m_spell.attributes_size() >= 2);
		if (m_spell.attributes(1) & spell_attributes_b::MeleeCombatStart)
		{
			GameUnitS* targetUnit = m_context.FindUnitByGuid(m_target.GetUnitTarget());
			if (targetUnit && !m_cast.GetExecuter().UnitIsFriendly(*targetUnit) && targetUnit->IsAlive())
			{
				m_cast.GetExecuter().StartAttack(std::static_pointer_cast<GameUnitS>(targetUnit->shared_from_this()));
			}
		}

		// Clear auras
		m_targetAuraContainers.clear();

		// Fallback for "Disabled While Active" spells: if the caster did not actually gain the
		// spell's aura (for example it was resisted, or the spell applies no self-aura), there is
		// nothing to defer the cooldown to. Apply the cooldown immediately so the spell is not left
		// permanently off cooldown. The normal-path cooldown was intentionally skipped above.
		if (disabledWhileActive && finalCD && !m_cooldownStartedOnCastStart)
		{
			GameUnitS& executer = m_cast.GetExecuter();
			if (!executer.HasAuraSpellFromCaster(m_spell.id(), executer.GetGuid()))
			{
				executer.StartDeferredSpellCooldown(m_spell);
			}
		}

		{
			auto callbacks = std::move(m_postEffectCallbacks);
			for (auto& cb : callbacks) cb();
		}

		if (strongCaster->IsUnit())
		{
			// Damage and heal effects raise their own proc events. Every other spell (a stun, a
			// self buff) raises the "no damage class" ones here, so talents can react to casting it.
			// Positive or negative follows the target, not the spell's positive flag, which self
			// buffs such as Evasive Step do not set.
			const bool raiseCastProcs = !m_isProc && !(m_spell.attributes(0) & spell_attributes::Passive) && !DealsDamageOrHealing(m_spell);
			GameUnitS& executer = m_cast.GetExecuter();

			for (const uint64 targetGuid : m_affectedTargetGuids)
			{
				if (GameUnitS* targetUnit = m_context.FindUnitByGuid(targetGuid))
				{
					targetUnit->RaiseTrigger(trigger_event::OnSpellHit, { m_spell.id() }, &executer);

					if (raiseCastProcs)
					{
						const bool hostile = targetUnit != &executer && !executer.UnitIsFriendly(*targetUnit);
						executer.TriggerProcEvent(hostile ? spell_proc_flags::DoneSpellNoneDmgClassNeg : spell_proc_flags::DoneSpellNoneDmgClassPos,
							targetUnit, 0, proc_ex_flags::NormalHit, m_spell.spellschool(), false, m_spell.familyflags());
						if (targetUnit != &executer)
						{
							targetUnit->TriggerProcEvent(hostile ? spell_proc_flags::TakenSpellNoneDmgClassNeg : spell_proc_flags::TakenSpellNoneDmgClassPos,
								&executer, 0, proc_ex_flags::NormalHit, m_spell.spellschool(), false, m_spell.familyflags());
						}
					}
				}
			}
		}
	}

	void SingleCastState::ApplyEffect(const proto::SpellEffect& effect)
	{
		namespace se = spell_effects;
		using FreeHandler = void(*)(SpellEffectContext&);
		static const std::unordered_map<uint32, FreeHandler> kHandlers
		{
			{se::Dummy,                  SpellEffects::HandleDummy},
			{se::InstantKill,            SpellEffects::HandleInstantKill},
			{se::PowerDrain,             SpellEffects::HandleDrainPower},
			{se::Heal,                   SpellEffects::HandleHeal},
			{se::Bind,                   SpellEffects::HandleBind},
			{se::QuestComplete,          SpellEffects::HandleQuestComplete},
			{se::WeaponDamageNoSchool,   SpellEffects::HandleWeaponDamageNoSchool},
			{se::CreateItem,             SpellEffects::HandleCreateItem},
			{se::WeaponDamage,           SpellEffects::HandleWeaponDamage},
			{se::TeleportUnits,          SpellEffects::HandleTeleportUnits},
			{se::Energize,               SpellEffects::HandleEnergize},
			{se::EnergizePct,            SpellEffects::HandleEnergizePct},
			{se::WeaponPercentDamage,    SpellEffects::HandleWeaponPercentDamage},
			{se::OpenLock,               SpellEffects::HandleOpenLock},
			{se::Dispel,                 SpellEffects::HandleDispel},
			{se::Summon,                 SpellEffects::HandleSummon},
			{se::SummonPet,              SpellEffects::HandleSummonPet},
			{se::TameCreature,           SpellEffects::HandleTameCreature},
			{se::LearnPetSpell,          SpellEffects::HandleLearnPetSpell},
			{se::SummonPersistentPet,    SpellEffects::HandleSummonPersistentPet},
			{se::GrantPersistentPet,     SpellEffects::HandleGrantPersistentPet},
			{se::DismissPet,             SpellEffects::HandleDismissPet},
			{se::RevivePet,              SpellEffects::HandleRevivePet},
			{se::LearnSpell,             SpellEffects::HandleLearnSpell},
			{se::Revive,                 SpellEffects::HandleRevive},
			{se::RevivePct,              SpellEffects::HandleRevivePct},
			{se::ApplyAura,              SpellEffects::HandleApplyAura},
			{se::ApplyAreaAura,          SpellEffects::HandleApplyAura},
			{se::PersistentAreaAura,     SpellEffects::HandlePersistentAreaAura},
			{se::SchoolDamage,           SpellEffects::HandleSchoolDamage},
			{se::HealthLeech,            SpellEffects::HandleHealthLeech},
			{se::EnvironmentalDamage,    SpellEffects::HandleEnvironmentalDamage},
			{se::ResetAttributePoints,   SpellEffects::HandleResetAttributePoints},
			{se::Parry,                  SpellEffects::HandleParry},
			{se::Block,                  SpellEffects::HandleBlock},
			{se::CriticalBlock,          SpellEffects::HandleCriticalBlock},
			{se::Dodge,                  SpellEffects::HandleDodge},
			{se::DualWield,              SpellEffects::HandleDualWield},
			{se::HealPct,                SpellEffects::HandleHealPct},
			{se::AddExtraAttacks,        SpellEffects::HandleAddExtraAttacks},
			{se::Charge,                 SpellEffects::HandleCharge},
			{se::InterruptSpellCast,     SpellEffects::HandleInterruptSpellCast},
			{se::ResetTalents,           SpellEffects::HandleResetTalents},
			{se::ChangeClass,            SpellEffects::HandleChangeClass},
			{se::TeachEmote,             SpellEffects::HandleTeachEmote},
			{se::TradeSkill,             SpellEffects::HandleTradeSkill},
			{se::Proficiency,            SpellEffects::HandleProficiency},
			{se::TriggerSpell,           SpellEffects::HandleTriggerSpell},
		};

		const auto it = kHandlers.find(effect.type());
		if (it == kHandlers.end()) return;

		// Data-driven conditional gating is evaluated by ApplyAllEffects before the first
		// effect runs, so effects skipped by their condition never reach this point.

		std::vector<GameObjectS*> targets;
		GetEffectTargets(effect, targets);
		SpellEffectContext ctx{
			m_context, effect, CalculateEffectBasePoints(effect), targets,
			[this](GameUnitS& u) -> AuraContainer& { return GetOrCreateAuraContainer(u); },
			[this](GameObjectS& o) { MarkAffectedTarget(o); }
		};
		it->second(ctx);
	}

	int32 SingleCastState::CalculateEffectBasePoints(const proto::SpellEffect& effect)
	{
		return static_cast<int32>(SpellEffects::CalculateBasePoints(m_context, effect));
	}

	uint32 SingleCastState::GetSpellPointsTotal(const proto::SpellEffect& effect, uint32 spellPower, uint32 bonusPct)
	{
		return 0;
	}

	void SingleCastState::MeleeSpecialAttack(const proto::SpellEffect& effect, bool basepointsArePct)
	{
		
	}


	bool SingleCastState::GetEffectTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets)
	{
		return m_targetResolver.ResolveEffectTargets(effect, targets);
	}

	void SingleCastState::MarkAffectedTarget(GameObjectS& target)
	{
		m_affectedTargetGuids.insert(target.GetGuid());
	}

	bool SingleCastState::EvaluateEffectCondition(const proto::SpellEffect& effect)
	{
		const uint32 conditionType = effect.conditiontype();
		if (conditionType == spell_effect_condition::None)
		{
			return true;
		}

		// Resolve which unit the condition is evaluated against.
		GameUnitS* conditionUnit = nullptr;
		switch (effect.conditiontarget())
		{
		case spell_effect_condition_target::Caster:
			conditionUnit = &m_cast.GetExecuter();
			break;
		case spell_effect_condition_target::PrimaryTarget:
		default:
			conditionUnit = m_context.FindUnitByGuid(m_target.GetUnitTarget());
			break;
		}

		// A missing condition unit means the predicate cannot be satisfied; the
		// safest behaviour is to skip the gated effect.
		if (!conditionUnit)
		{
			return false;
		}

		const uint64 casterGuid = m_cast.GetExecuter().GetGuid();
		switch (conditionType)
		{
		case spell_effect_condition::TargetHasAuraFromCaster:
			return conditionUnit->HasAuraSpellFromCaster(effect.conditionvalue(), casterGuid);
		case spell_effect_condition::TargetMissingAuraFromCaster:
			return !conditionUnit->HasAuraSpellFromCaster(effect.conditionvalue(), casterGuid);
		default:
			// Unknown condition type - fail safe by not applying the effect so that
			// authored data which relies on an unimplemented predicate does not
			// silently behave as "always apply".
			WLOG("Spell " << m_spell.id() << " effect " << effect.index() << " uses unknown condition type " << conditionType);
			return false;
		}
	}

	void SingleCastState::InternalSpellEffectWeaponDamage(const proto::SpellEffect& effect, SpellSchool school)
	{
		std::vector<GameObjectS*> targets;
		GetEffectTargets(effect, targets);
		SpellEffectContext ctx{ m_context, effect, CalculateEffectBasePoints(effect), targets,
			[this](GameUnitS& u) -> AuraContainer& { return GetOrCreateAuraContainer(u); },
			[this](GameObjectS& o) { MarkAffectedTarget(o); } };
		SpellEffects::HandleInternalWeaponDamage(ctx, school);
	}

	AuraContainer& SingleCastState::GetOrCreateAuraContainer(GameUnitS& target)
	{
		const uint64 targetGuid = target.GetGuid();
		const auto it = m_targetAuraContainers.find(targetGuid);
		if (it != m_targetAuraContainers.end())
		{
			return *it->second;
		}

		GameTime duration = m_spell.duration();
		if (duration != 0)	// Infinite duration is infinite, nothing to modify here!
		{
			m_cast.GetExecuter().ApplySpellMod(spell_mod_op::Duration, m_spell.id(), duration);
		}

		auto& container = (m_targetAuraContainers[targetGuid] = std::make_unique<AuraContainer>(target, m_cast.GetExecuter().GetGuid(), m_spell, duration, m_itemGuid));
		if (m_target.HasUnitTarget())
		{
			container->SetSpellTargetGuid(m_target.GetUnitTarget());
		}
		container->SetCastSpellMods(m_spellMods);
		return *container;
	}

	void SingleCastState::SendEndCast(SpellCastResult result)
	{
		auto& executer = m_cast.GetExecuter();
		auto* worldInstance = m_context.GetWorldInstance();

		if (result != spell_cast_result::CastOkay)
		{
			m_endCastFailure = result;
		}

		NotifyCastEnded(result == spell_cast_result::CastOkay);

		if (!worldInstance || m_spell.attributes(0) & spell_attributes::Passive)
		{
			return;
		}

		const uint64 casterId = executer.GetGuid();
		const uint32 spellId = m_spell.id();

		if (result == spell_cast_result::CastOkay)
		{
			// Instead of self-targeting, use unit target
			SpellTargetMap targetMap = m_target;
			if (targetMap.GetTargetMap() == spell_cast_target_flags::Self)
			{
				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
				targetMap.SetUnitTarget(executer.GetGuid());
			}

			// Cooldown has already been started at cast start for flagged spells. "Disabled While
			// Active" spells report no cooldown here as well: their cooldown only begins once the
			// aura fades and is then sent to the client via a dedicated SpellCooldown packet.
			const bool disabledWhileActive = (m_spell.attributes(0) & spell_attributes::DisabledWhileActive) != 0;
			const GameTime cooldownMs = (m_cooldownStartedOnCastStart || disabledWhileActive) ? 0 : CalculateFinalCooldown();

			// For cast-time spells the global cooldown was already sent via SpellStart; only
			// instant casts (no SpellStart) need to communicate it here.
			const uint32 globalCooldownMs = (m_castTime == 0) ? static_cast<uint32>(m_appliedGlobalCooldownMs) : 0;

			m_context.SendPacketFromCaster(
				[casterId, spellId, &targetMap, cooldownMs, globalCooldownMs](game::OutgoingPacket& out_packet)
				{
					out_packet.Start(game::realm_client_packet::SpellGo);
					out_packet
						<< io::write_packed_guid(casterId)
						<< io::write<uint32>(spellId)
						<< io::write<GameTime>(GetAsyncTimeMs())
						<< targetMap
						<< io::write<uint32>(cooldownMs)
						<< io::write<uint32>(globalCooldownMs);
					out_packet.Finish();
				});

			// The spell has gone off (SpellGo sent). Break any Cast-interrupt auras (e.g. Stealth) now,
			// before the spell's effects are applied by the caller, so the victim can already see the
			// caster when the effects land and it enters combat. Without this, an instant opener cast
			// from Stealth would deal its damage while still concealed - the victim would enter combat,
			// fail to see the attacker, and immediately reset. Procs (e.g. the auto-attack spell) are
			// not deliberate casts and must not trigger this; they rely on the Attack interrupt flag.
			if (!m_isProc)
			{
				executer.RemoveCastInterruptAuras(m_spell);
			}
		}
		else
		{
			// Rollback cast-start cooldown if the cast did not succeed.
			if (m_cooldownStartedOnCastStart)
			{
				executer.SetCooldown(m_spell.id(), 0);
				m_cooldownStartedOnCastStart = false;
				m_cooldownStartedAtCastStartMs = 0;
			}

			// Roll back the global cooldown that was triggered when the cast started.
			if (m_globalCooldownTriggered)
			{
				executer.SetGlobalCooldown(0);
				m_globalCooldownTriggered = false;
			}

			m_context.SendPacketFromCaster(
				[casterId, spellId, result](game::OutgoingPacket& out_packet)
				{
					out_packet.Start(game::realm_client_packet::SpellFailure);
					out_packet
						<< io::write_packed_guid(casterId)
						<< io::write<uint32>(spellId)
						<< io::write<GameTime>(GetAsyncTimeMs())
						<< io::write<uint8>(result);
					out_packet.Finish();
				});
		}
	}

	void SingleCastState::SendChannelEnded()
	{
		if (!m_channelStartSent)
		{
			return;
		}

		m_channelStartSent = false;

		const uint64 casterId = m_cast.GetExecuter().GetGuid();
		m_context.SendPacketFromCaster(
			[casterId](game::OutgoingPacket& out_packet)
			{
				out_packet.Start(game::realm_client_packet::ChannelUpdate);
				out_packet
					<< io::write_packed_guid(casterId)
					<< io::write<GameTime>(0);
				out_packet.Finish();
			});
	}

	void SingleCastState::OnCastFinished()
	{
		auto strongThis = shared_from_this();

		const auto strongCaster = std::static_pointer_cast<GameUnitS>(m_cast.GetExecuter().shared_from_this());
		GameUnitS::CastSpellModsScope spellModsScope(*strongCaster, m_spellMods);

		if (m_castTime > 0)
		{
			if (!m_context.GetWorldInstance())
			{
				m_hasFinished = true;
				// Notify here so m_selfHold is released; without this the cast state leaks.
				NotifyCastEnded(false);
				return;
			}

			// TODO: Range check etc.
		}

		m_hasFinished = true;

		// Re-validate only the conditions that can change during a cast: target liveness and range,
		// and the equipped weapons. Other player/caster requirements were already checked in
		// Activate() and cannot change mid-cast.
		if (!ValidateTargetRequirements(ResolveUnitTarget()))
		{
			return;
		}

		// Bags can fill up while a long craft is being cast, and the weapon can be swapped; end the
		// cast before anything is consumed.
		if (GamePlayerS* playerCaster = m_context.GetPlayerExecutor())
		{
			if (!ValidateWeaponRequirement(*playerCaster))
			{
				return;
			}

			if (const SpellCastResult spaceResult = CheckCreateItemSpace(m_spell, playerCaster->GetProject(), playerCaster->GetInventory()); spaceResult != spell_cast_result::CastOkay)
			{
				SendEndCast(spaceResult);
				return;
			}
		}

		// Before anything is paid: a cast whose item is gone must not cost anything. The item can also be
		// one of its own reagents (scraps combined into leather), so paying may destroy it, which is no
		// reason to fail afterwards.
		if (!ConsumeItem())
		{
			SendEndCast(spell_cast_result::FailedError);
			return;
		}

		if (!ConsumePower()) 
		{
			return;
		}

		if (!ConsumeReagents()) 
		{
			return;
		}

		SendEndCast(spell_cast_result::CastOkay);

		// The spell has gone off. Before its effects, so that they can not lose what they grant themselves.
		if (!m_isProc)
		{
			m_spellMods->UseCharges();
		}

		if (GamePlayerS* playerCaster = m_context.GetPlayerExecutor(); playerCaster && m_spell.skill() != 0)
		{
			std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
			if (ApplyTradeSkillUp(m_spell, playerCaster->GetTradeSkills(), distribution(randomGenerator)))
			{
				playerCaster->tradeSkillChanged(m_spell.skill());
			}
		}

		if (m_spell.speed() > 0.0f)
		{
			uint64 unitTargetGuid = 0;
			GameUnitS* targetUnit = nullptr;
			if (m_target.HasUnitTarget() && (unitTargetGuid = m_target.GetUnitTarget()) != 0)
			{
				targetUnit = m_context.FindUnitByGuid(unitTargetGuid);
				if (targetUnit != nullptr)
				{
					const float distance = ::sqrtf(m_cast.GetExecuter().GetSquaredDistanceTo(targetUnit->GetPosition(), true));
					const GameTime travelTimeMs = static_cast<GameTime>(distance / m_spell.speed() * 1000.0f);

					// Calculate spell impact delay
					auto strongTarget = std::static_pointer_cast<GameUnitS>(targetUnit->shared_from_this());

					// This will be executed on the impact
					m_impactCountdown.ended.connect(
						[this, strongThis, strongTarget]() mutable
						{
							const auto currentTime = GetAsyncTimeMs();
							const auto& targetLoc = strongTarget->GetPosition();

							// If end quals start time, we are at 100% progress
							const float percentage = (m_projectileEnd == m_projectileStart) ? 1.0f : static_cast<float>(currentTime - m_projectileStart) / static_cast<float>(m_projectileEnd - m_projectileStart);
							const Vector3 projectilePos = m_projectileOrigin.Lerp(m_projectileDest, percentage);
							const float dist = (targetLoc - projectilePos).GetLength();
							const GameTime timeMS = (dist / m_spell.speed()) * 1000;

							m_projectileOrigin = projectilePos;
							m_projectileDest = targetLoc;
							m_projectileStart = currentTime;
							m_projectileEnd = currentTime + timeMS;

							if (timeMS >= 50)
							{
								m_impactCountdown.SetEnd(currentTime + std::min<GameTime>(timeMS, 200));
							}
							else
							{
								strongThis->ApplyAllEffects();
								strongTarget.reset();
								strongThis.reset();
							}
						});

					// The caster may start its next cast before this one lands, which replaces this
					// state as the current one. AbandonCast must still reach the projectile, or it
					// lands on a caster that has left the world in the meantime. Procs are tracked
					// from the start.
					if (!m_isProc)
					{
						m_cast.TrackDetachedCast(shared_from_this());
					}

					m_projectileStart = GetAsyncTimeMs();
					m_projectileEnd = m_projectileStart + travelTimeMs;
					m_projectileOrigin = m_cast.GetExecuter().GetPosition();
					m_projectileDest = targetUnit->GetPosition();
					m_impactCountdown.SetEnd(m_projectileStart + std::min<GameTime>(travelTimeMs, 200));

					// This spell's effects - and with them its cooldown - are resolved only once the
					// projectile lands. The SpellGo packet sent above already told the client the
					// cooldown runs from now, so start it on the server now as well: leaving it to the
					// impact let the caster fire again while the first projectile was still in flight,
					// with nothing but the global cooldown in the way.
					ApplySpellCooldown();
				}
			}
		}
		else
		{
			ApplyAllEffects();
		}
		m_cast.GetExecuter().RaiseTrigger(trigger_event::OnSpellCast, { m_spell.id() }, &m_cast.GetExecuter());
	}

	void SingleCastState::OnTargetKilled(GameUnitS*)
	{
		auto strongThis = shared_from_this();
		StopCast(spell_interrupt_flags::Any);
	}

	void SingleCastState::OnTargetDespawned(GameObjectS&)
	{
		auto strongThis = shared_from_this();
		StopCast(spell_interrupt_flags::Any);
	}

	void SingleCastState::OnUserDamaged()
	{

	}

	void SingleCastState::ExecuteMeleeAttack()
	{
	}
}




