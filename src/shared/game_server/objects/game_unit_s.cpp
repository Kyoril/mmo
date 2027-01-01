// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_unit_s.h"

#include "game_server/ai/unreachable_target.h"

#include "game_server/cc_movement_controller.h"
#include "game_server/pets/pet_manager.h"
#include "game_server/emote_utils.h"
#include "game_server/world/each_tile_in_sight.h"
#include "game_server/world/world_instance.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/spells/weapon_requirement.h"
#include "game_server/spells/auto_attack_rage.h"
#include "base/assign_on_exit.h"
#include "base/utilities.h"
#include "base/localization.h"
#include "binary_io/vector_sink.h"
#include "game/chat_type.h"
#include "game/movement_speed.h"
#include "game/spell_negativity.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include "game/id_mask.h"
#include "game/loot.h"
#include "proto_data/project.h"
#include "shared/proto_data/combat_settings.pb.h"

namespace mmo
{
	namespace
	{
		float ApplyPctModifier(const float baseValue, const int32 pct)
		{
			return baseValue * ((100.0f + static_cast<float>(pct)) / 100.0f);
		}
	}

	uint32 UnitStats::DeriveFromBaseWithFactor(const uint32 statValue, const uint32 baseValue, const uint32 factor)
	{
		// Check if just at minimum
		if (statValue <= baseValue)
		{
			return statValue;
		}

		// Init with minimum value
		uint32 result = baseValue;

		// Apply factor to difference
		result += (statValue - baseValue) * factor;

		return result;
	}

	PendingMovementChange::PendingMovementChange()
	{
		counter = 0;
		changeType = MovementChangeType::Invalid;
		speed = 0.0f;
		timestamp = 0;
	}

	GameUnitS::GameUnitS(const proto::Project &project, TimerQueue &timers)
		: GameObjectS(project), m_timers(timers), m_despawnCountdown(timers), m_attackSwingCountdown(timers), m_offhandSwingCountdown(timers), m_regenCountdown(timers), m_pvpCombatCountdown(timers)
	{
		// Setup unit mover
		m_mover = make_unique<UnitMover>(*this);

		// Create CC movement controller (drives wander for feared/disoriented NPCs)
		m_ccMovementController = std::make_unique<CCMovementController>(*this);

		// Create spell caster
		m_spellCast = std::make_unique<SpellCast>(m_timers, *this);

		// Subscribe to cast completion once, for the unit's lifetime. m_spellCast is created here and
		// never replaced, and its `ended` signal is raised for every cast -- an instant one
		// synchronously from inside StartCast. Subscribing per cast instead left the subscription
		// alive after the cast that made it, so every later instant cast was delivered twice: once
		// through that stale subscription, and once through a manual call on the instant path.
		m_castEndedConnection = m_spellCast->ended.connect(this, &GameUnitS::OnSpellCastEnded);

		m_regenCountdown.ended.connect(this, &GameUnitS::OnRegeneration);
		m_despawnCountdown.ended.connect(this, &GameUnitS::OnDespawnTimer);
		m_attackSwingCountdown.ended.connect(this, &GameUnitS::OnAttackSwing);
		m_offhandSwingCountdown.ended.connect(this, &GameUnitS::OnOffhandAttackSwing);
		m_pvpCombatCountdown.ended.connect(this, &GameUnitS::OnPvpCombatTimer);
	}

	GameUnitS::~GameUnitS()
	{
		m_auras.clear();
	}

	void GameUnitS::Initialize()
	{
		GameObjectS::Initialize();

		SetStandState(unit_stand_state::Stand);

		// Initialize unit mods
		for (size_t i = 0; i < unit_mods::End; ++i)
		{
			m_unitMods[i][unit_mod_type::BaseValue] = 0.0f;
			m_unitMods[i][unit_mod_type::TotalValue] = 0.0f;
			m_unitMods[i][unit_mod_type::BasePct] = 1.0f;
			m_unitMods[i][unit_mod_type::TotalPct] = 1.0f;
		}

		m_speedBonus.fill(1.0f);

		// Initialize some values
		Set(object_fields::Type, ObjectTypeId::Unit);
		Set(object_fields::Scale, 1.0f);

		Set(object_fields::Entry, -1);

		// Set unit values
		Set(object_fields::Health, 60u);
		Set(object_fields::MaxHealth, 60u);

		Set(object_fields::Mana, 100);
		Set(object_fields::Rage, 0);
		Set(object_fields::Energy, 100);

		Set(object_fields::MaxMana, 100);
		Set(object_fields::MaxRage, 100);
		Set(object_fields::MaxEnergy, 100);

		Set<int32>(object_fields::PowerType, power_type::Mana);

		// Base attack time of one second
		Set(object_fields::BaseAttackTime, 2000);
		Set<float>(object_fields::AttackSpeedMultiplier, GetAttackSpeedMultiplier());
		Set<float>(object_fields::MinDamage, 2.0f);
		Set<float>(object_fields::MaxDamage, 2.0f);
	}

	void GameUnitS::TriggerDespawnTimer(GameTime despawnDelay)
	{
		m_despawnCountdown.SetEnd(GetAsyncTimeMs() + despawnDelay);
	}

	void GameUnitS::WriteObjectUpdateBlock(io::Writer &writer, const FieldFilter& filter, bool creation, bool spawned) const
	{
		GameObjectS::WriteObjectUpdateBlock(writer, filter, creation, spawned);

		// Speeds — if there is a pending forced speed change (ack not yet received),
		// write the pending target speed so the object update does not overwrite the
		// ForceMoveSetXxxSpeed the client already applied locally.
		const auto getWriteSpeed = [this](MovementType type, MovementChangeType changeType) -> float
		{
			for (const auto& change : m_pendingMoveChanges)
			{
				if (change.changeType == changeType)
				{
					return change.speed;
				}
			}
			return GetSpeed(type);
		};

		writer
			<< io::write<float>(getWriteSpeed(movement_type::Walk,           MovementChangeType::SpeedChangeWalk))
			<< io::write<float>(getWriteSpeed(movement_type::Run,            MovementChangeType::SpeedChangeRun))
			<< io::write<float>(getWriteSpeed(movement_type::Backwards,      MovementChangeType::SpeedChangeRunBack))
			<< io::write<float>(getWriteSpeed(movement_type::Swim,           MovementChangeType::SpeedChangeSwim))
			<< io::write<float>(getWriteSpeed(movement_type::SwimBackwards,  MovementChangeType::SpeedChangeSwimBack))
			<< io::write<float>(getWriteSpeed(movement_type::Flight,         MovementChangeType::SpeedChangeFlightSpeed))
			<< io::write<float>(getWriteSpeed(movement_type::FlightBackwards,MovementChangeType::SpeedChangeFlightBackSpeed))
			<< io::write<float>(getWriteSpeed(movement_type::Turn,           MovementChangeType::SpeedChangeTurnRate));
	}

	uint8 GameUnitS::GetFieldAudience(const GameUnitS& viewer) const
	{
		// A pet is as open to its owner as the owner's own character.
		const GameUnitS& owner = GetTopOwner();
		if (&owner == &viewer)
		{
			return field_audience::All;
		}

		// Relations no field is declared for are not worked out: this runs per viewer and update.
		uint8 audience = field_audience::Everyone;
		if constexpr ((UsedFieldAudiences & field_audience::Group) != 0)
		{
			if (owner.IsPlayer() && viewer.IsPlayer() && owner.AsPlayer().GetGroupId() != 0 &&
				owner.AsPlayer().GetGroupId() == viewer.AsPlayer().GetGroupId())
			{
				audience |= field_audience::Group;
			}
		}

		if constexpr ((UsedFieldAudiences & (field_audience::Friendly | field_audience::Hostile)) != 0)
		{
			if (UnitIsFriendly(viewer))
			{
				audience |= field_audience::Friendly;
			}
			else if (UnitIsEnemy(viewer))
			{
				audience |= field_audience::Hostile;
			}
		}

		return audience;
	}

	void GameUnitS::RefreshStats()
	{
		// Regeneration rates are about to be recomputed: everything regenerated so far was earned
		// at the old rates.
		SettleRegeneration();
	}

	const Vector3 &GameUnitS::GetPosition() const
	{
		m_lastPosition = m_mover->GetCurrentLocation();
		return m_lastPosition;
	}

	float GameUnitS::GetModifierValue(UnitMods mod, UnitModType type) const
	{
		return m_unitMods[mod][type];
	}

	float GameUnitS::GetCalculatedModifierValue(const UnitMods mod) const
	{
		const float baseVal = GetModifierValue(mod, unit_mod_type::BaseValue);
		const float basePct = GetModifierValue(mod, unit_mod_type::BasePct);
		const float totalVal = GetModifierValue(mod, unit_mod_type::TotalValue);
		const float totalPct = GetModifierValue(mod, unit_mod_type::TotalPct);

		return (baseVal * basePct + totalVal) * totalPct;
	}

	float GameUnitS::CalculateModifiedValue(const UnitMods mod, const float baseValue) const
	{
		const float baseVal = GetModifierValue(mod, unit_mod_type::BaseValue) + baseValue;
		const float basePct = GetModifierValue(mod, unit_mod_type::BasePct);
		const float totalVal = GetModifierValue(mod, unit_mod_type::TotalValue);
		const float totalPct = GetModifierValue(mod, unit_mod_type::TotalPct);

		return (baseVal * basePct + totalVal) * totalPct;
	}

	void GameUnitS::SetModifierValue(UnitMods mod, UnitModType type, float value)
	{
		m_unitMods[mod][type] = value;
	}

	void GameUnitS::UpdateModifierValue(UnitMods mod, UnitModType type, float amount, bool apply)
	{
		if (mod >= unit_mods::End || type >= unit_mod_type::End)
		{
			return;
		}

		switch (type)
		{
		case unit_mod_type::BaseValue:
		case unit_mod_type::TotalValue:
		{
			m_unitMods[mod][type] += (apply ? amount : -amount);
			break;
		}

		case unit_mod_type::BasePct:
		case unit_mod_type::TotalPct:
		{
			if (amount == -100.0f)
			{
				amount = -99.99f;
			}
			m_unitMods[mod][type] *= (apply ? (100.0f + amount) / 100.0f : 100.0f / (100.0f + amount));
			break;
		}

		default:
			break;
		}

		RefreshStats();
	}

	void GameUnitS::UpdateTotalPctPoints(const UnitMods mod, const float points, const bool apply)
	{
		if (mod >= unit_mods::End)
		{
			return;
		}

		m_unitMods[mod][unit_mod_type::TotalPct] += (apply ? points : -points) / 100.0f;
		RefreshStats();
	}

	uint32 GameUnitS::ApplyMaxHealthModifiers(const uint32 baseMaxHealth) const
	{
		// Rounded: adding and removing percentages leaves tiny errors that must not cost a point.
		return static_cast<uint32>(std::max(1.0f, std::round(CalculateModifiedValue(unit_mods::Health, static_cast<float>(baseMaxHealth)))));
	}

	void GameUnitS::CapHealth()
	{
		if (GetHealth() > GetMaxHealth())
		{
			Set<uint32>(object_fields::Health, GetMaxHealth());
		}
	}

	PendingMovementChange GameUnitS::PopPendingMovementChange()
	{
		ASSERT(!m_pendingMoveChanges.empty());

		PendingMovementChange change = m_pendingMoveChanges.front();
		m_pendingMoveChanges.pop_front();

		return change;
	}

	void GameUnitS::PushPendingMovementChange(PendingMovementChange change)
	{
		m_pendingMoveChanges.emplace_back(change);
	}

	void GameUnitS::StartCharge(const Vector3 &target, const float speed, const float acceptanceRadius)
	{
		if (m_netUnitWatcher)
		{
			// Player controlled: notify the client first and wait for the ack before starting
			// the actual movement, so the client stops sending movement packets in time.
			const uint32 ackId = GenerateAckId();

			PendingMovementChange change;
			change.counter = ackId;
			change.changeType = MovementChangeType::Charge;
			change.timestamp = GetAsyncTimeMs();
			change.chargeInfo.x = target.x;
			change.chargeInfo.y = target.y;
			change.chargeInfo.z = target.z;
			change.chargeInfo.speed = speed;
			change.chargeInfo.acceptanceRadius = acceptanceRadius;
			PushPendingMovementChange(change);

			m_netUnitWatcher->OnPendingCharge(speed, ackId);
		}
		else
		{
			// AI controlled units charge immediately.
			GetMover().MoveTo(target, speed, acceptanceRadius);
		}
	}

	bool GameUnitS::HasTimedOutPendingMovementChange() const
	{
		/// A flat timeout tolerance value in milliseconds. If an expected client ack hasn't been received
		/// within this amount of time, it is handled as a disconnect. Note that this value doesn't mean that you
		/// get kicked immediatly after 750 ms, as the check is performed in the movement packet handler. So,
		/// if you don't move, for example, the ack can be delayed an infinite amount of time until you finally move.
		static constexpr GameTime ClientAckTimeoutToleranceMs = 1500;

		// No pending movement change = no timed out change
		if (m_pendingMoveChanges.empty())
		{
			return false;
		}

		// Compare timestamp
		const GameTime now = GetAsyncTimeMs();
		const GameTime timeout = m_pendingMoveChanges.front().timestamp + ClientAckTimeoutToleranceMs;
		return (timeout <= now);
	}

	bool GameUnitS::IsInteractable(const GameUnitS &interactor) const
	{
		// Check visibility first
		if (!CanBeSeenBy(interactor))
		{
			return false;
		}

		if (!interactor.IsAlive())
		{
			WLOG("Can't interact while dead");
			return false;
		}

		if (!IsAlive())
		{
			WLOG("Npc is dead and thus can't be interacted with");
			return false;
		}

		if (IsInCombat())
		{
			WLOG("Npc is in combat and thus can't be interacted with");
			return false;
		}

		if (interactor.UnitIsEnemy(*this))
		{
			WLOG("Npc is enemy and thus can't be interacted with");
			return false;
		}

		const float interactionDistance = interactor.GetInteractionDistance();
		if (GetSquaredDistanceTo(interactor.GetPosition(), true) > interactionDistance * interactionDistance)
		{
			WLOG("Too far away from npc to interact with");
			return false;
		}

		return true;
	}

	float GameUnitS::GetInteractionDistance() const
	{
		// Keep interaction range in sync with the loot range so the client-side
		// pre-checks (which use LootDistance) and the server-side validation agree.
		return LootDistance;
	}

	void GameUnitS::RaiseTrigger(trigger_event::Type e, GameUnitS *triggeringUnit)
	{
		WLOG("RaiseTrigger not implemented for unit " << log_hex_digit(GetGuid()));
	}

	void GameUnitS::RaiseTrigger(trigger_event::Type e, const std::vector<uint32> &data, GameUnitS *triggeringUnit)
	{
		WLOG("RaiseTrigger not implemented for unit " << log_hex_digit(GetGuid()));
	}

	void GameUnitS::SetStandState(const unit_stand_state::Type standState)
	{
		const unit_stand_state::Type previous = GetStandState();
		Set<uint32>(object_fields::StandState, standState);

		// Standing up interrupts auras flagged to break when the unit is no longer seated.
		if (previous != unit_stand_state::Stand && standState == unit_stand_state::Stand)
		{
			RemoveAurasByInterrupt(spell_aura_interrupt_flags::NotSeated);
		}

		// Only players raise this: the base RaiseTrigger logs "not implemented", so raising it
		// for every creature spawned with a stand state would be pure log noise. The changed
		// check also keeps the constructor's SetStandState(Stand) - which writes the value the
		// field already holds - from raising anything during object creation.
		if (previous != standState && IsPlayer() && GetWorldInstance() != nullptr)
		{
			RaiseTrigger(trigger_event::OnPlayerStandStateChanged,
				{ static_cast<uint32>(standState) }, this);
		}
	}

	void GameUnitS::OnDespawn()
	{
		// A cast must never outlive the unit performing it. SingleCastState keeps itself alive
		// through m_selfHold and reaches its caster through a raw SpellCast&, and it owns its own
		// subscriptions - the cast-time countdown and the target's despawned signal. Destroying a
		// unit mid-cast therefore left a live state pointing at freed memory, and it went on to
		// dereference the dead caster from whichever of those fired first: the countdown ending, or
		// the target leaving the world. Tearing the cast down here happens while the unit is still
		// fully alive, which drops m_selfHold and every subscription with it.
		m_spellCast->AbandonCast();

		// Temporary pets never outlive their owner's stay in the world (despawn, logout, map change).
		if (m_pets)
		{
			m_pets->DespawnTemporaryPets();
		}

		// Capture persistable auras before clearing them: the despawn fires the despawned signal
		// (via GameObjectS::OnDespawn) which is what triggers a character save, by which point the
		// live aura list would otherwise already be empty.
		m_despawnAuraSnapshot = GetPersistentAuras();

		// Losing the auras can lower the maximum health and mana, which caps the current values. The
		// save has to keep what the unit had: the auras are back when it enters its next world.
		SettleRegeneration();
		const uint32 health = GetHealth();
		const uint32 mana = Get<uint32>(object_fields::Mana);
		m_auras.clear();
		Set<uint32>(object_fields::Health, health);
		Set<uint32>(object_fields::Mana, mana);

		GameObjectS::OnDespawn();
	}

	void GameUnitS::SetLevel(uint32 newLevel)
	{
		Set(object_fields::Level, newLevel);

		RefreshStats();

		// Ensure health, mana and powers are maxed out on level up
		Set(object_fields::Health, GetMaxHealth());
		Set(object_fields::Mana, Get<uint32>(object_fields::MaxMana));
		Set(object_fields::Energy, Get<uint32>(object_fields::MaxEnergy));
	}

	void GameUnitS::Relocate(const Vector3 &position, const Radian &facing)
	{
		if (m_movementInfo.IsChangingPosition())
		{
			m_spellCast->StopCast(spell_interrupt_flags::Movement);
		}

		GameObjectS::Relocate(position, facing);
	}

	void GameUnitS::ApplyMovementInfo(const MovementInfo &info)
	{
		// m_movementInfo still holds the previous snapshot until GameObjectS::ApplyMovementInfo
		// below overwrites it, so we can use it to detect state transitions.
		const bool wasSwimming = m_movementInfo.IsSwimming();

		if (info.IsChangingPosition())
		{
			for (const auto &aura : m_auras)
			{
				aura->NotifyOwnerMoved();
			}

			m_spellCast->StopCast(spell_interrupt_flags::Movement);
		}

		// Turning interrupts auras flagged to break on turning (consistent with the flag-based
		// Move handling above).
		if (info.IsTurning())
		{
			RemoveAurasByInterrupt(spell_aura_interrupt_flags::Turning);
		}

		// Handle swimming state transitions (entering / leaving water).
		if (const bool isSwimming = info.IsSwimming(); wasSwimming != isSwimming)
		{
			if (isSwimming)
			{
				// Just started swimming (entered water).
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::NotAboveWater);
			}
			else
			{
				// Just stopped swimming (left water).
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::NotUnderWater);
			}
		}

		GameObjectS::ApplyMovementInfo(info);
	}

	bool GameUnitS::CanBeSeenBy(const GameUnitS &other) const
	{
		// Can always see yourself!
		if (&other == this)
		{
			return true;
		}

		switch (m_visibility)
		{
		case unit_visibility::On:
			return true;

		case unit_visibility::GroupStealth:
			{
				if (other.IsGameMaster())
				{
					return true;
				}

				// Party members can always see stealthed group mates
				const auto* stealthedPlayer = dynamic_cast<const GamePlayerS*>(this);
				const auto* observingPlayer = dynamic_cast<const GamePlayerS*>(&other);
				if (stealthedPlayer && observingPlayer &&
					stealthedPlayer->GetGroupId() != 0 &&
					stealthedPlayer->GetGroupId() == observingPlayer->GetGroupId())
				{
					return true;
				}

				return other.CanDetectStealthedUnit(*this);
			}

		// TODO: Handle other values here except the default
		default:
			return other.IsGameMaster();
		}
	}

	bool GameUnitS::CanDetectStealthedUnit(const GameUnitS &stealthed) const
	{
		// Dead units don't detect anything
		if (!IsAlive())
		{
			return false;
		}

		// A stealthed unit outside of the observer's front cone can never be seen
		if (!IsFacingTowards(stealthed))
		{
			return false;
		}

		const int32 observerLevel = Get<int32>(object_fields::Level);
		const int32 stealthLevel = stealthed.Get<int32>(object_fields::Level);

		float detectionRange = stealth::BaseDetectionRange;
		if (observerLevel > stealthLevel)
		{
			detectionRange += static_cast<float>(observerLevel - stealthLevel) * stealth::RangePerLevelAbove;
		}
		else if (observerLevel < stealthLevel)
		{
			detectionRange -= static_cast<float>(stealthLevel - observerLevel) * stealth::RangePerLevelBelow;
		}

		detectionRange = Clamp<float>(detectionRange, stealth::MinDetectionRange, stealth::MaxDetectionRange);

		return GetSquaredDistanceTo(stealthed.GetPosition(), true) <= detectionRange * detectionRange;
	}

	PowerType GameUnitS::GetPowerTypeByUnitMod(UnitMods mod)
	{
		switch (mod)
		{
		case unit_mods::Rage:
			return power_type::Rage;
		case unit_mods::Energy:
			return power_type::Energy;

		default:
			break;
		}

		return power_type::Mana;
	}

	UnitMods GameUnitS::GetUnitModByStat(uint8 stat)
	{
		ASSERT(stat < MaxAttributes);
		return static_cast<UnitMods>(unit_mods::AttributeStart + stat);
	}

	UnitMods GameUnitS::GetUnitModByPower(PowerType power)
	{
		switch (power)
		{
		case power_type::Rage:
			return unit_mods::Rage;
		case power_type::Energy:
			return unit_mods::Energy;

		default:
			break;
		}

		return unit_mods::Mana;
	}

	auto GameUnitS::SpellHasCooldown(const uint32 spellId, uint32 spellCategory, const uint32 cooldownFlags) const -> bool
	{
		const auto now = GetAsyncTimeMs();

		// Every spell respects the global cooldown unless it is explicitly flagged to ignore it.
		if ((cooldownFlags & spell_cooldown_flags::NoGlobalCooldown) == 0 && m_globalCooldownEnd > now)
		{
			return true;
		}

		if (const auto it = m_spellCooldowns.find(spellId); it != m_spellCooldowns.end() && it->second > now)
		{
			return true;
		}

		if (spellCategory != 0)
		{
			if (const auto it2 = m_spellCategoryCooldowns.find(spellCategory); it2 != m_spellCategoryCooldowns.end() && it2->second > now)
			{
				return true;
			}
		}

		return false;
	}

	bool GameUnitS::HasSpell(uint32 spellId) const
	{
		return std::find_if(m_spells.begin(), m_spells.end(), [spellId](const auto &spell)
							{ return spell->id() == spellId; }) != m_spells.end();
	}

	void GameUnitS::SetInitialSpells(const std::vector<uint32> &spellIds)
	{
		ASSERT(m_spells.empty());
		m_spells.clear();

		for (const auto &spellId : spellIds)
		{
			const auto *spell = m_project.spells.getById(spellId);
			if (!spell)
			{
				WLOG("Unknown spell " << spellId << " in list of initial spells for unit " << log_hex_digit(GetGuid()));
				continue;
			}

			// Check race requirement
			if (IsPlayer())
			{
				GamePlayerS &playerCaster = AsPlayer();
				if (spell->racemask() != 0 && !(spell->racemask() & IdMaskBit(playerCaster.GetRaceEntry()->id())))
				{
					WLOG("Spell " << spellId << " is not usable by the players race");
					continue;
				}

				// Check class requirement
				if (spell->classmask() != 0 && !(spell->classmask() & IdMaskBit(playerCaster.GetClassEntry()->id())))
				{
					WLOG("Spell " << spellId << " is not usable by the players class");
					continue;
				}
			}

			m_spells.insert(spell);
		}
	}

	void GameUnitS::AddSpell(const uint32 spellId, bool activatePassiveImmediately)
	{
		const auto *spell = m_project.spells.getById(spellId);
		if (!spell)
		{
			WLOG("Unable to add unknown spell " << spellId << " to unit " << log_hex_digit(GetGuid()));
			return;
		}

		if (m_spells.contains(spell))
		{
			return;
		}

		// Check race requirement
		if (IsPlayer())
		{
			GamePlayerS &playerCaster = AsPlayer();
			if (spell->racemask() != 0 && !(spell->racemask() & IdMaskBit(playerCaster.GetRaceEntry()->id())))
			{
				WLOG("Spell " << spellId << " is not usable by the players race");
				return;
			}

			// Check class requirement
			if (spell->classmask() != 0 && !(spell->classmask() & IdMaskBit(playerCaster.GetClassEntry()->id())))
			{
				WLOG("Spell " << spellId << " is not usable by the players class");
				return;
			}
		}

		auto it = m_spells.insert(spell);
		if (!it.second)
		{
			WLOG("Unit did already know this spell!");
			return;
		}

		OnSpellLearned(*spell);

		// Activate passive spell immediately if requested
		if (activatePassiveImmediately && (spell->attributes(0) & spell_attributes::Passive))
		{
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Self);
			CastSpell(targetMap, *spell, 0, true, 0);
		}
	}

	void GameUnitS::RemoveSpell(const uint32 spellId)
	{
		const auto *spell = m_project.spells.getById(spellId);
		if (!spell)
		{
			WLOG("Unable to remove unknown spell " << spellId << " from unit " << log_hex_digit(GetGuid()));
			return;
		}

		if (m_spells.erase(spell) < 1)
		{
			return;
		}

		// Remove applied auras due to spell removal
		RemoveAllAurasFromCaster(GetGuid(), spellId);

		// Auras the spell's TriggerSpell effects cast on this unit go with it (a talent rank casting hidden
		// passive sub-spells), unless a spell this unit still knows grants them too. One level deep.
		for (const auto &effect : spell->effects())
		{
			const uint32 triggerSpellId = effect.triggerspell();
			if (effect.type() != spell_effects::TriggerSpell || triggerSpellId == 0)
			{
				continue;
			}

			const bool stillGranted = std::any_of(m_spells.begin(), m_spells.end(), [triggerSpellId](const proto::SpellEntry* known)
				{
					if (known->id() == triggerSpellId)
					{
						return true;
					}

					return std::any_of(known->effects().begin(), known->effects().end(), [triggerSpellId](const proto::SpellEffect& knownEffect)
						{
							return knownEffect.type() == spell_effects::TriggerSpell && knownEffect.triggerspell() == triggerSpellId;
						});
				});
			if (!stillGranted)
			{
				RemoveAllAurasFromCaster(GetGuid(), triggerSpellId);
			}
		}

		RefreshAbilityEffects(*spell);

		OnSpellUnlearned(*spell);
	}

	void GameUnitS::RefreshAbilityEffects(const proto::SpellEntry &spell)
	{
		for (const auto &effect : spell.effects())
		{
			switch (effect.type())
			{
			case spell_effects::Block:
				NotifyCanBlock(false);
				break;
			case spell_effects::Dodge:
				NotifyCanDodge(false);
				break;
			case spell_effects::Parry:
				NotifyCanParry(false);
				break;
			case spell_effects::CriticalBlock:
				NotifyCanCriticalBlock(false);
				break;
			case spell_effects::DualWield:
				NotifyCanDualWield(false);
				break;
			}
		}
	}

	void GameUnitS::ActivatePassiveSpells()
	{
		// Iterate through all known spells and activate passive ones
		for (const auto* spell : m_spells)
		{
			if (spell && (spell->attributes(0) & spell_attributes::Passive))
			{
				SpellTargetMap targetMap;
				targetMap.SetTargetMap(spell_cast_target_flags::Self);
				CastSpell(targetMap, *spell, 0, true, 0);
			}
		}
	}

	const std::unordered_set<const proto::SpellEntry *> &GameUnitS::GetSpells() const
	{
		return m_spells;
	}

	void GameUnitS::SetCooldown(const uint32 spellId, const GameTime cooldownTimeMs)
	{
		if (cooldownTimeMs == 0)
		{
			m_spellCooldowns.erase(spellId);
		}
		else
		{
			m_spellCooldowns[spellId] = GetAsyncTimeMs() + cooldownTimeMs;
		}
	}

	void GameUnitS::StartDeferredSpellCooldown(const proto::SpellEntry& spell)
	{
		// Determine the base cooldown: prefer the spell's own cooldown, fall back to its category cooldown.
		GameTime finalCD = spell.cooldown();
		if (finalCD == 0)
		{
			finalCD = spell.categorycooldown();
		}

		if (finalCD == 0)
		{
			// Spell has no cooldown at all - nothing to defer.
			return;
		}

		// Apply spell-mod adjustments (e.g. talents that reduce cooldowns), mirroring the normal
		// cast-time cooldown calculation.
		ApplySpellMod(spell_mod_op::Cooldown, spell.id(), finalCD);
		if (finalCD == 0)
		{
			return;
		}

		SetCooldown(spell.id(), finalCD);
		if (spell.categorycooldown() > 0)
		{
			SetSpellCategoryCooldown(spell.category(), spell.categorycooldown());
		}

		// Let the owning client know so the action bar can start showing the cooldown sweep now.
		spellCooldownStarted(spell.id(), finalCD);
	}

	void GameUnitS::SetSpellCategoryCooldown(const uint32 spellCategory, const GameTime cooldownTimeMs)
	{
		// Category 0 is "no category". Storing a cooldown for it would put every uncategorised
		// spell - almost all of them - on a shared cooldown.
		if (spellCategory == 0)
		{
			return;
		}

		if (cooldownTimeMs == 0)
		{
			m_spellCategoryCooldowns.erase(spellCategory);
		}
		else
		{
			m_spellCategoryCooldowns[spellCategory] = GetAsyncTimeMs() + cooldownTimeMs;
		}
	}

	void GameUnitS::LockSpellSchool(const uint32 spellSchool, const GameTime durationMs)
	{
		if (durationMs == 0)
		{
			m_spellSchoolLockouts.erase(spellSchool);
		}
		else
		{
			m_spellSchoolLockouts[spellSchool] = GetAsyncTimeMs() + durationMs;
		}
	}

	bool GameUnitS::IsSpellSchoolLocked(const uint32 spellSchool) const
	{
		const auto it = m_spellSchoolLockouts.find(spellSchool);
		return it != m_spellSchoolLockouts.end() && it->second > GetAsyncTimeMs();
	}

	void GameUnitS::SetGlobalCooldown(const GameTime cooldownTimeMs)
	{
		if (cooldownTimeMs == 0)
		{
			m_globalCooldownEnd = 0;
		}
		else
		{
			m_globalCooldownEnd = GetAsyncTimeMs() + cooldownTimeMs;
		}
	}

	void GameUnitS::ResetCooldowns()
	{
		std::vector<uint32> spellIds;
		spellIds.reserve(m_spellCooldowns.size());
		for (const auto& [spellId, cooldownEnd] : m_spellCooldowns)
		{
			spellIds.push_back(spellId);
		}

		m_spellCooldowns.clear();
		m_spellCategoryCooldowns.clear();
		m_spellSchoolLockouts.clear();
		m_globalCooldownEnd = 0;

		OnCooldownsReset();

		spellCooldownsReset(spellIds);
	}

	GameTime GameUnitS::GetGlobalCooldownDuration() const
	{
		return GetCombatSettings().global_cooldown_ms();
	}

	SpellCastResult GameUnitS::CastSpell(const SpellTargetMap &target, const proto::SpellEntry &spell, const uint32 castTimeMs, bool isProc, uint64 itemGuid, bool ignoreKnownSpellCheck, const SubSpellOrigin &origin)
	{
		if (!isProc && itemGuid == 0 && !ignoreKnownSpellCheck && !HasSpell(spell.id()))
		{
			WLOG("Unit does not know spell " << spell.id());
			return spell_cast_result::FailedNotKnown;
		}

		// No casting while gliding (spells and item uses alike). Procs and server-authoritative
		// casts (ignoreKnownSpellCheck: trigger actions such as a portal's teleport) are not the
		// glider's own action and still go off.
		if (!isProc && !ignoreKnownSpellCheck && GetMovementInfo().IsGliding())
		{
			return spell_cast_result::FailedMoving;
		}

		SpellCastResult r = m_spellCast->StartCast(spell, target, castTimeMs, isProc, itemGuid, origin);

		// A proc does not occupy the caster and never reports its end through SpellCast::ended, so
		// it must not report a start either: creature AI would wait for an end that never comes.
		if (r == spell_cast_result::CastOkay && !isProc)
		{
			// A harmful spell cast at something attackable (neutral included) is an attack: assisting
			// pets join in. Others (a tame, a dispel or an inspect cast at an enemy) are not, or pets
			// would attack a tame target. A player's target is remembered even before it has pets, so
			// pets it summons into the fight know what to attack.
			PetManager* pets = IsPlayer() ? &GetPets() : m_pets.get();
			if (pets && target.HasUnitTarget() && m_worldInstance && IsHarmfulSpell(spell))
			{
				if (GameUnitS* victim = m_worldInstance->FindByGuid<GameUnitS>(target.GetUnitTarget()); victim && UnitCanAttack(*victim))
				{
					pets->OnOwnerAttack(*victim);
				}
			}

			startedCasting(spell);

			// NOTE: Cast-interrupt auras (e.g. Stealth) are intentionally NOT removed here. For instant
			// spells StartCast() runs the whole cast synchronously - SpellGo and effect application
			// included - so removing them at this point would happen AFTER the effects have already
			// landed. The removal is instead performed at the SpellGo moment (before effects) inside
			// the cast state via RemoveCastInterruptAuras(). See that method for details.
		}

		// Only a cast that takes time occupies the attacker. Stopping the swing here is both the
		// pause itself and the marker OnSpellCastEnded reads afterwards to tell such a cast apart
		// from an instant one, which must leave the swing rhythm alone.
		//
		// Nothing is wired up for the cast ending: the constructor already subscribed to
		// SpellCast::ended, which fires for every cast. An instant cast has in fact already been
		// through OnSpellCastEnded by this point -- StartCast resolves it synchronously.
		if (r == spell_cast_result::CastOkay && castTimeMs > 0)
		{
			StopSwingForCast();
		}

		return r;
	}

	void GameUnitS::CancelCast(SpellInterruptFlags reason, GameTime interruptCooldown) const
	{
		m_spellCast->StopCast(reason, interruptCooldown);
	}

	bool GameUnitS::IsCasting() const
	{
		return m_spellCast->GetSpell() != nullptr;
	}

	void GameUnitS::InterruptCastDueToControlEffect() const
	{
		const proto::SpellEntry* spell = m_spellCast->GetSpell();
		if (!spell)
		{
			// Nothing is being cast or channeled.
			return;
		}

		// Spells may be flagged usable while in a given crowd control state. Such spells
		// must keep casting even when the matching control effect is applied. This mirrors
		// the checks performed in SingleCastState::Validate() when a cast is started.
		const bool usableWhileStunned = spell->attributes_size() >= 2 &&
			(spell->attributes(1) & spell_attributes_b::UsableWhileStunned) != 0;
		const bool usableWhileSleeping = spell->attributes_size() >= 2 &&
			(spell->attributes(1) & spell_attributes_b::UsableWhileSleeping) != 0;
		const bool usableWhileFeared = spell->attributes_size() >= 2 &&
			(spell->attributes(1) & spell_attributes_b::UsableWhileFeared) != 0;

		if ((IsStunned() && !usableWhileStunned) ||
			(IsSleeping() && !usableWhileSleeping) ||
			(IsFeared() && !usableWhileFeared))
		{
			// Force the interrupt regardless of the spell's interruptflags - a crowd control
			// effect always interrupts a cast that is not explicitly allowed during it.
			m_spellCast->StopCast(spell_interrupt_flags::Any);
		}
	}

	uint32 GameUnitS::Damage(uint32 damage, uint32 school, GameUnitS *instigator, DamageType damageType)
	{
		// Health regenerated up to this moment counts before the damage lands
		SettleRegeneration();

		// Developer/test cheat: absorb everything without touching health, threat or procs.
		// Placed at the top of Damage() deliberately: this is the single choke point every
		// damage source funnels through (auto-attacks, periodic auras, spell effects), so one
		// check here covers them all regardless of school or damage type.
		if (m_godmode)
		{
			return 0;
		}

		uint32 health = Get<uint32>(object_fields::Health);
		if (health < 1)
		{
			return 0;
		}

		// Check if the unit is immune to damage. A character whose player watches a cutscene is.
		if (Get<uint32>(object_fields::Flags) & (unit_flags::Immune | unit_flags::InCutscene))
		{
			return 0;
		}

		// Check if the unit is immune to the damage school of this damage (e.g. granted by a
		// DamageImmunity aura). Immune damage is fully negated - no health is lost, no threat is
		// generated and no proc events are triggered. Callers are responsible for still sending the
		// appropriate damage notification packet with an "immune" flag set.
		if (IsImmuneToSchool(school))
		{
			return 0;
		}

		const uint32 prevHealthPct = static_cast<int32>(static_cast<float>(health) / static_cast<float>(GetMaxHealth()) * 100.0f);

		if (IsPlayer() && instigator && instigator->IsPlayer())
		{
			SetInCombat(true, true);
			instigator->SetInCombat(true, true);
		}

		RaiseTrigger(trigger_event::OnDamaged, instigator);

		if (health < damage)
		{
			damage = health;
			health = 0;
		}
		else
		{
			health -= damage;
		}

		// A unit that can not die takes the hit but is refilled instead of reaching zero health.
		if (health < 1 && !CanDie())
		{
			health = std::max<uint32>(1, GetMaxHealth());
		}

		Set<uint32>(object_fields::Health, health);
		OnDamageTaken(instigator, damage);
		takenDamage(instigator, school, damageType);
		damageTakenAmount(instigator, damage, school);
		if (instigator)
		{
			instigator->doneDamage(*this, school, damageType);
		}

		// Direct hits break casts that opted in through their Damage interrupt flag. Periodic damage
		// does not, and a killing blow stops the cast through OnKilled anyway.
		if (damage > 0 && health > 0 && damageType != damage_type::Periodic)
		{
			m_spellCast->StopCast(spell_interrupt_flags::Damage);
		}

		// Notify health dropped below
		const uint32 healthPercent = static_cast<int32>(static_cast<float>(health) / static_cast<float>(GetMaxHealth()) * 100.0f);
		RaiseTrigger(trigger_event::OnHealthDroppedBelow, {healthPercent, prevHealthPct}, instigator);

		// Generate rage when taking damage if rage is the power type. Damage from the surroundings gives
		// none, or rage could be built up before a fight. A missing instigator alone does not mean that:
		// periodic damage outlives its caster.
		if (damageType != damage_type::Environmental && Get<uint32>(object_fields::PowerType) == power_type::Rage)
		{
			const float rageConversion = static_cast<float>((0.0091107836 * GetLevel() * GetLevel()) + 3.225598133 * GetLevel()) + 4.2652911f;
			const float addRage = (static_cast<float>(damage) / rageConversion) * 2.5f
				* GetRageGenerationMultiplier();
			AddPower(power_type::Rage, static_cast<int32>(addRage));
		}

		// Kill event
		if (health < 1)
		{
			OnKilled(instigator);
			if (instigator)
			{
				instigator->TriggerProcEvent(spell_proc_flags::Kill, this, damage, 0, school, false, 0);
			}
		}

		return damage;
	}

	int32 GameUnitS::Heal(uint32 amount, GameUnitS *instigator)
	{
		SettleRegeneration();

		uint32 health = Get<uint32>(object_fields::Health);
		if (health < 1)
		{
			return 0;
		}

		// Raise unit trigger
		RaiseTrigger(trigger_event::OnHealed, instigator);

		// Every spell heal (direct, periodic, percentage, leech) flows through here, so the
		// healing taken percentage is applied once, in this single place.
		amount = ScaleHealingTaken(amount);

		const uint32 maxHealth = Get<uint32>(object_fields::MaxHealth);
		if (health >= maxHealth)
		{
			return 0;
		}

		if (health + amount > maxHealth)
		{
			amount = maxHealth - health;
		}

		Set<uint32>(object_fields::Health, health + amount);
		healedAmount(instigator, amount);
		return static_cast<int32>(amount);
	}

	uint32 GameUnitS::ScaleHealingTaken(const uint32 amount) const
	{
		return static_cast<uint32>(std::floor(static_cast<float>(amount) * GetHealingTakenMultiplier()));
	}

	void GameUnitS::GenerateHealingThreat(GameUnitS& healer, uint32 effectiveHealing)
	{
		// Over-heal and dead healers never generate threat.
		if (effectiveHealing == 0 || !healer.IsAlive())
		{
			return;
		}

		// Fast path: nothing is attacking this unit, so there is no threat to distribute.
		const size_t attackerCount = m_attackingUnits.size();
		if (attackerCount == 0)
		{
			return;
		}

		// Healing threat mirrors the classic model: half the effective healing, split evenly
		// across all enemies currently attacking the healed unit so that a single heal cannot
		// rip aggro off every mob at once.
		const float threatPerAttacker = (static_cast<float>(effectiveHealing) * 0.5f) / static_cast<float>(attackerCount);

		ForEachAttacker([&healer, threatPerAttacker](const GameUnitS& attacker)
		{
			// Only creatures maintain a threat table; player attackers (PvP) ignore healing threat.
			if (attacker.IsPlayer())
			{
				return;
			}

			// Routes through the creature combat state, which adds the healer to its threat list
			// and pulls the healer into combat via AddAttackingUnit.
			attacker.threatened(healer, threatPerAttacker);
		});
	}

	void GameUnitS::SpellDamageLog(uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags,
								   const proto::SpellEntry &spell, uint32 blocked)
	{
		if (m_netUnitWatcher)
		{
			m_netUnitWatcher->OnSpellDamageLog(targetGuid, amount, school, flags, spell, blocked);
			return;
		}

		// Pets and summons have no connection of their own: whoever owns them (through any number of
		// owners, e.g. a pet's summon) sees the numbers.
		if (GetOwnerGuid() != 0)
		{
			const GameUnitS& owner = GetTopOwner();
			if (&owner != this && owner.m_netUnitWatcher)
			{
				owner.m_netUnitWatcher->OnOwnedUnitSpellDamageLog(GetGuid(), targetGuid, amount, school, flags, spell, blocked);
			}
		}
	}

	void GameUnitS::SendAttackerStateUpdate(uint64 victimGuid, uint32 hitInfo, uint32 victimState,
		uint32 totalDamage, uint32 school, uint32 absorbedDamage, uint32 resistedDamage, uint32 blockedDamage)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::Protocol::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::AttackerStateUpdate);
		packet
			<< io::write_packed_guid(GetGuid())
			<< io::write_packed_guid(victimGuid)
			<< io::write<uint32>(hitInfo)
			<< io::write<uint32>(victimState)
			<< io::write<uint32>(totalDamage)
			<< io::write<uint32>(school)
			<< io::write<uint32>(absorbedDamage)
			<< io::write<uint32>(resistedDamage)
			<< io::write<uint32>(blockedDamage);
		packet.Finish();
		ForEachSubscriberInSight(
			[&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer);
			});
	}

	void GameUnitS::EnvironmentalDamageLog(uint64 targetGuid, uint32 amount, EnvironmentalDamageType type)
	{
		if (!m_netUnitWatcher)
		{
			return;
		}

		m_netUnitWatcher->OnEnvironmentalDamageLog(targetGuid, amount, type);
	}

	void GameUnitS::Kill(GameUnitS *killer)
	{
		if (!CanDie())
		{
			Set<uint32>(object_fields::Health, std::max<uint32>(1, GetMaxHealth()));
			return;
		}

		Set<uint32>(object_fields::Health, 0);
		OnKilled(killer);
	}

	void GameUnitS::StartRegeneration() const
	{
		if (m_regenActive)
		{
			return;
		}

		// Nothing regenerated while inactive: start counting from now
		auto& self = const_cast<GameUnitS&>(*this);
		self.m_regenSettledAt = GetAsyncTimeMs();
		self.m_regenRemainder.fill(0.0f);
		m_regenActive = true;
		self.UpdateRegenRateFields();
		ScheduleRegenSync();
	}

	void GameUnitS::StopRegeneration() const
	{
		if (!m_regenActive)
		{
			return;
		}

		auto& self = const_cast<GameUnitS&>(*this);
		self.SettleRegeneration();
		m_regenActive = false;
		m_regenCountdown.Cancel();
		self.UpdateRegenRateFields();
	}

	void GameUnitS::ApplyAura(std::shared_ptr<AuraContainer> &&aura)
	{
		ASSERT(aura);

		// Dead units carry no auras: OnKilled removed them, and a spell whose own damage killed
		// the target applies its auras afterwards (e.g. a damage-over-time on the corpse).
		// Passive auras survive death, and spells flagged to work on or while dead keep theirs.
		if (!IsAlive() &&
			(aura->GetSpell().attributes(0) & (spell_attributes::Passive | spell_attributes::CanTargetDead | spell_attributes::CastableWhileDead)) == 0)
		{
			return;
		}

		// SingleTargetPerCaster: evict this aura from the previous target before applying here
		if (static_cast<SpellStackingRule>(aura->GetSpell().stacking_rule()) == SpellStackingRule::SingleTargetPerCaster)
		{
			GameUnitS* caster = aura->GetCaster();
			if (caster)
			{
				const uint32 baseSpellId = aura->GetBaseSpellId();
				auto mapIt = caster->m_singleTargetAuras.find(baseSpellId);
				if (mapIt != caster->m_singleTargetAuras.end())
				{
					if (auto prevTarget = mapIt->second.lock())
					{
						// Remove the old aura from the previous target
						prevTarget->RemoveAllAurasFromCaster(aura->GetCasterId(), aura->GetSpellId());
					}
				}
				// Record this unit as the new target for this spell
				caster->m_singleTargetAuras[baseSpellId] = std::static_pointer_cast<GameUnitS>(shared_from_this());
			}
		}

		// CategoryExclusive: remove all auras from the same caster in the same stacking category
		if (static_cast<SpellStackingRule>(aura->GetSpell().stacking_rule()) == SpellStackingRule::CategoryExclusive)
		{
			const uint32 categoryId = aura->GetStackingCategoryId();
			const uint64 casterId   = aura->GetCasterId();
			if (categoryId > 0)
			{
				for (auto it = m_auras.begin(); it != m_auras.end();)
				{
					auto& existing = *it;
					if (existing->GetStackingCategoryId() == categoryId &&
						existing->GetCasterId() == casterId)
					{
						it = m_auras.erase(it);
					}
					else
					{
						++it;
					}
				}
			}
		}

		// UniquePerTarget with a stacking category: evict ALL auras (any caster) in the same category.
		// This enforces mutual exclusivity across different spells that share a category.
		if (static_cast<SpellStackingRule>(aura->GetSpell().stacking_rule()) == SpellStackingRule::UniquePerTarget)
		{
			const uint32 categoryId = aura->GetStackingCategoryId();
			if (categoryId > 0)
			{
				for (auto it = m_auras.begin(); it != m_auras.end();)
				{
					auto& existing = *it;
					if (existing->GetStackingCategoryId() == categoryId)
					{
						it = m_auras.erase(it);
					}
					else
					{
						++it;
					}
				}
			}
		}

		// UniquePerTarget: a weaker aura does not replace the stronger one of another caster
		if (std::any_of(m_auras.begin(), m_auras.end(), [&aura](const std::shared_ptr<AuraContainer>& existing)
			{
				return aura->YieldsToStrongerAura(*existing);
			}))
		{
			return;
		}

		// Remove existing auras that this aura should overwrite
		for (auto it = m_auras.begin(); it != m_auras.end();)
		{
			auto& existingAura = *it;
			const auto result = aura->ShouldOverwriteAura(*existingAura);

			switch (result)
			{
			case AuraApplicationResult::Extend:
				// Refresh the existing aura in-place: extend duration and update stack count.
				// Do NOT erase the existing aura. Do NOT emplace the incoming one.
				existingAura->TakeOverPeriodicStrength(*aura);
				existingAura->RefreshAura(aura->GetSpell());
				return;  // Exit ApplyAura entirely — existing aura stays, incoming dropped.
			case AuraApplicationResult::Replace:
				// Same spell, same caster: refresh duration in place instead of
				// remove + re-add. Avoids sending a restore-then-slow speed pair to
				// the client which would briefly restore full movement speed.
				if (aura->GetSpellId() == existingAura->GetSpellId() &&
					aura->GetCasterId() == existingAura->GetCasterId())
				{
					existingAura->TakeOverPeriodicStrength(*aura);
					existingAura->RefreshAura(aura->GetSpell());
					return;
				}
				// Genuine replacement (higher rank / OnlyOneStackTotal across casters).
				// Check if aura is same base spell but lower rank
				if (aura->HasSameBaseSpellId(existingAura->GetSpell()) && aura->GetSpellRank() < existingAura->GetSpellRank())
				{
					// We can't override a higher rank with a lower rank spell
					// TODO: Report back cast failure?
					++it;
				}
				else
				{
					it = m_auras.erase(it);
				}
				break;

			case AuraApplicationResult::Reject:
			default:
				++it;
				break;
			}
		}

		// Weapon-bound auras on other units: remember the target, so the caster can take them back
		// when its weapon changes (GamePlayerS::RefreshWeaponBoundAuras). Recorded only here, where the
		// aura is really added: an in-place refresh above keeps an aura that was recorded already.
		const bool weaponBound = HasWeaponRequirement(aura->GetSpell());
		if (weaponBound && aura->GetCasterId() != GetGuid())
		{
			GameUnitS* caster = aura->GetCaster();
			const auto self = std::static_pointer_cast<GameUnitS>(weak_from_this().lock());
			if (caster && self)
			{
				// Drop despawned targets first: the list is otherwise only pruned on weapon changes,
				// and an expired weak_ptr keeps the creature's make_shared allocation alive.
				auto& targets = caster->m_weaponBoundAuraTargets;
				targets.erase(std::remove_if(targets.begin(), targets.end(), [](const std::weak_ptr<GameUnitS>& target)
					{
						return target.expired();
					}), targets.end());

				const bool listed = std::any_of(targets.begin(), targets.end(), [&self](const std::weak_ptr<GameUnitS>& target)
					{
						return !target.owner_before(self) && !self.owner_before(target);
					});
				if (!listed)
				{
					targets.push_back(self);
				}
			}
		}

		// Apply new aura
		m_auras.emplace_back(aura);

		// A player's own weapon-bound passive (a talent) starts suspended without its weapon:
		// RefreshWeaponBoundAuras applies it once the weapon is equipped.
		if (weaponBound && IsPlayer() && aura->GetCasterId() == GetGuid() &&
			(aura->GetSpell().attributes(0) & spell_attributes::Passive) != 0 &&
			!AsPlayer().MeetsWeaponRequirement(aura->GetSpell()))
		{
			return;
		}

		aura->SetApplied(true);
	}

	void GameUnitS::RemoveAllAurasDueToItem(const uint64 itemGuid)
	{
		ASSERT(itemGuid != 0);

		// Remove existing auras first
		for (auto it = m_auras.begin(); it != m_auras.end();)
		{
			if (auto &existingAura = *it; existingAura->IsApplied() && existingAura->GetItemGuid() == itemGuid)
			{
				it = m_auras.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	void GameUnitS::RemoveAllAurasFromCaster(const uint64 casterGuid, uint32 spellId)
	{
		ASSERT(casterGuid != 0);

		// Remove existing auras first
		for (auto it = m_auras.begin(); it != m_auras.end();)
		{
			// Check for spell match first
			if (spellId != 0 && (*it)->GetSpellId() != spellId)
			{
				++it;
				continue;
			}

			// Unapplied auras are left alone, except suspended passives: a weapon-bound passive is
			// unapplied while its weapon is missing, and unlearning the spell must still remove it.
			if (auto &existingAura = *it; existingAura->GetCasterId() == casterGuid &&
				(existingAura->IsApplied() || (existingAura->GetSpell().attributes(0) & spell_attributes::Passive)))
			{
				it = m_auras.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	void GameUnitS::ModifyPetPassiveSpell(const uint32 spellId, const bool apply)
	{
		if (apply)
		{
			m_petPassiveSpells.push_back(spellId);
			return;
		}

		const auto it = std::find(m_petPassiveSpells.begin(), m_petPassiveSpells.end(), spellId);
		if (it != m_petPassiveSpells.end())
		{
			m_petPassiveSpells.erase(it);
		}
	}

	void GameUnitS::RemoveAurasFromOtherCasters()
	{
		std::vector<std::shared_ptr<AuraContainer>> aurasToRemove;
		for (auto &aura : m_auras)
		{
			if (aura->GetSpell().attributes(0) & spell_attributes::Passive)
			{
				continue;
			}

			if (aura->GetCasterId() == GetGuid())
			{
				continue;
			}

			aurasToRemove.push_back(aura);
		}

		for (auto &aura : aurasToRemove)
		{
			aura->SetApplied(false);
			RemoveAura(aura);
		}
	}

	void GameUnitS::RemoveAura(const std::shared_ptr<AuraContainer> &aura)
	{
		ASSERT(aura);

		// Remove existing auras first
		for (auto it = m_auras.begin(); it != m_auras.end();)
		{
			if (auto &existingAura = *it; existingAura == aura)
			{
				it = m_auras.erase(it);
				return;
			}
			else
			{
				++it;
			}
		}
	}

	void GameUnitS::RemoveAurasByInterrupt(const uint32 interruptFlags, const uint32 excludeSpellId)
	{
		if (interruptFlags == 0)
		{
			return;
		}

		// Collect matching auras first so that removing them (which mutates m_auras) does
		// not invalidate the iterator we are looping over.
		std::vector<std::shared_ptr<AuraContainer>> aurasToRemove;
		for (const auto& aura : m_auras)
		{
			// Never remove an aura applied by the very spell that triggered this interrupt.
			// Otherwise an instant self-buff (e.g. Stealth flagged with the Cast interrupt) would
			// remove the aura it just granted itself as part of the same cast.
			if (excludeSpellId != 0 && aura->GetSpellId() == excludeSpellId)
			{
				continue;
			}

			if (aura->GetSpell().aurainterruptflags() & interruptFlags)
			{
				aurasToRemove.push_back(aura);
			}
		}

		for (const auto& aura : aurasToRemove)
		{
			aura->SetApplied(false);
			RemoveAura(aura);
		}

		// Removing a concealment aura (Stealth / Invisibility) normally recomputes visibility
		// asynchronously (HandleModStealth posts NotifyVisibilityChanged to the next tick to avoid
		// reentrancy during aura application). An interrupt, however, is immediately followed on the
		// same frame by the very action that broke it - the auto-attack swing or the spell's effects,
		// which deal damage and drag the victim into combat. If visibility were still stale at that
		// point the victim would enter combat unable to see the (still "stealthed") attacker and
		// instantly reset. Recompute synchronously here so CanBeSeenBy() is correct before damage lands.
		if (!aurasToRemove.empty())
		{
			NotifyVisibilityChanged();
		}
	}

	uint32 GameUnitS::RemoveAurasByType(const AuraType type)
	{
		// Collected first: removing an aura mutates m_auras.
		std::vector<std::shared_ptr<AuraContainer>> aurasToRemove;
		for (const auto& aura : m_auras)
		{
			if (aura->IsApplied() && aura->HasEffect(type))
			{
				aurasToRemove.push_back(aura);
			}
		}

		for (const auto& aura : aurasToRemove)
		{
			aura->SetApplied(false);
			RemoveAura(aura);
		}

		return static_cast<uint32>(aurasToRemove.size());
	}

	void GameUnitS::RemoveCastInterruptAuras(const proto::SpellEntry& spell)
	{
		// Spells flagged NotBreakCastInterruptAuras (e.g. a Sprint buff) are exempt so they can be
		// cast without breaking any of the caster's Cast-interrupt auras (Stealth and the like).
		const bool notBreakCastAuras = spell.attributes_size() >= 2 &&
			(spell.attributes(1) & spell_attributes_b::NotBreakCastInterruptAuras) != 0;
		if (notBreakCastAuras)
		{
			return;
		}

		// Exclude the spell being cast so an instant self-buff carrying the Cast interrupt flag
		// (e.g. Stealth) does not remove the aura it just applied to itself.
		RemoveAurasByInterrupt(spell_aura_interrupt_flags::Cast, spell.id());
	}

	bool GameUnitS::RemoveAuraBySpellId(const uint32 spellId, const uint64 casterId)
	{
		ASSERT(spellId != 0);

		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			const auto& aura = *it;
			if (aura->GetSpellId() == spellId)
			{
				// Check for caster id as well when removing?
				if (casterId != 0 && aura->GetCasterId() != casterId)
				{
					continue;
				}

				// Check if the aura is positive (negative auras can't be cancelled)
				const auto& spell = aura->GetSpell();
				RemoveAura(aura);
				return true;
			}
		}
		return false;
	}

	bool GameUnitS::HasAuraSpellFromCaster(uint32 spellId, uint64 casterId)
	{
		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			if (auto &existingAura = *it; existingAura->GetCasterId() == casterId && existingAura->GetSpellId() == spellId)
			{
				return true;
			}
		}

		return false;
	}

	bool GameUnitS::HasAuraSpell(uint32 spellId) const
	{
		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			if ((*it)->GetSpellId() == spellId)
			{
				return true;
			}
		}

		return false;
	}

	void GameUnitS::BuildAuraPacket(io::Writer &writer) const
	{
		writer << io::write_packed_guid(GetGuid());

		uint32 visibleAuraCount = 0;
		const size_t countPos = writer.Sink().Position();
		writer << io::write<uint32>(visibleAuraCount);

		// Iterate through visible auras
		for (const auto &aura : m_auras)
		{
			if (aura->IsVisible())
			{
				aura->WriteAuraUpdate(writer);
				visibleAuraCount++;
			}
		}

		// Write actual visible aura count
		writer.Sink().Overwrite(countPos, reinterpret_cast<const char *>(&visibleAuraCount), sizeof(uint32));
	}

	std::vector<PersistentAuraData> GameUnitS::GetPersistentAuras() const
	{
		std::vector<PersistentAuraData> result;

		for (const auto& aura : m_auras)
		{
			if (!aura)
			{
				continue;
			}

			const proto::SpellEntry& spell = aura->GetSpell();

			// Only non-passive auras that are not granted by equipment are persisted.
			if (spell.attributes(0) & spell_attributes::Passive)
			{
				continue;
			}

			if (aura->GetItemGuid() != 0)
			{
				continue;
			}

			// Skip auras that are about to expire (an expiring aura with no remaining time would
			// otherwise be misinterpreted as a non-expiring aura on restore).
			const GameTime remaining = aura->GetRemainingTime();
			if (aura->DoesExpire() && remaining == 0)
			{
				continue;
			}

			PersistentAuraData data;
			data.spellId = spell.id();
			data.casterId = aura->GetCasterId();
			data.remainingDuration = remaining;
			data.stackCount = aura->GetStackCount();

			for (const auto& effect : aura->GetAuraEffects())
			{
				PersistentAuraEffect effectData;
				effectData.effectIndex = effect->GetEffect().index();
				effectData.basePoints = effect->GetUnscaledBasePoints();
				data.effects.push_back(effectData);
			}

			result.push_back(std::move(data));
		}

		// If the live aura list has already been cleared (e.g. during despawn) but we captured a
		// snapshot just before, fall back to that so a save can still persist the auras.
		if (result.empty() && !m_despawnAuraSnapshot.empty())
		{
			return m_despawnAuraSnapshot;
		}

		return result;
	}

	std::vector<PersistentCooldownData> GameUnitS::GetPersistentCooldowns() const
	{
		std::vector<PersistentCooldownData> result;

		const GameTime now = GetAsyncTimeMs();
		for (const auto& [spellId, end] : m_spellCooldowns)
		{
			if (end <= now)
			{
				continue;
			}

			PersistentCooldownData data;
			data.spellId = spellId;
			data.remainingMs = end - now;
			result.push_back(data);
		}

		return result;
	}

	void GameUnitS::RestorePersistentAuras(const std::vector<PersistentAuraData>& auras)
	{
		// Movement changes caused by restored auras must bypass the client-ack round-trip:
		// restore happens before the spawn packet is sent, so the correct speeds are already
		// part of the initial object creation packet and there is nothing for the client to ack.
		m_restoringAuras = true;

		// Restoring is no cast: charged modifiers ("your next spell ...") that are active right now belong to a
		// later one. What an effect gained from such a modifier before the save is not persisted.
		const auto noCastMods = std::make_shared<const CastSpellMods>();

		for (const auto& data : auras)
		{
			const proto::SpellEntry* spell = GetProject().spells.getById(data.spellId);
			if (!spell)
			{
				WLOG("Unable to restore persisted aura: unknown spell " << data.spellId);
				continue;
			}

			// The stand state is not part of the persisted character data - it always resets to
			// Stand on login (see Initialize()) regardless of how the character was left sitting
			// or kneeling. An aura that requires the owner to stay seated (NotSeated in its
			// interrupt flags, e.g. the Resting buff, Food, Drink) would therefore be restored
			// with no way to ever lose it: standing up next produces no Sit->Stand transition, so
			// RemoveAurasByInterrupt(NotSeated) never fires. Rather than restore a permanent
			// buff the character never earned, drop such auras here whenever the owner isn't
			// currently seated. This is deliberately done at the restore site, not the save
			// site: the save has no way to know what the stand state will be on the next login,
			// and a future feature that does persist stand state would then work correctly here
			// with no further change.
			if ((spell->aurainterruptflags() & spell_aura_interrupt_flags::NotSeated) != 0 &&
				!IsSitting())
			{
				continue;
			}

			// The strength of the effects comes from their caster, who can be somebody else in this world.
			GameUnitS* caster = m_worldInstance ? m_worldInstance->FindByGuid<GameUnitS>(data.casterId) : nullptr;
			CastSpellModsScope noCastModsScope(caster ? *caster : *this, noCastMods);

			// The container must keep the spell's full base duration (RefreshAura extends by and
			// caps at it on re-cast); only the first application is shortened to the persisted
			// remaining time.
			auto container = std::make_shared<AuraContainer>(*this, data.casterId, *spell, spell->duration(), 0);
			if (data.remainingDuration > 0)
			{
				container->SetInitialRemainingTime(data.remainingDuration);
			}

			for (const auto& effectData : data.effects)
			{
				if (effectData.effectIndex >= static_cast<uint32>(spell->effects_size()))
				{
					continue;
				}

				container->AddAuraEffect(spell->effects(effectData.effectIndex), effectData.basePoints);
			}

			container->SetStackCount(data.stackCount);
			ApplyAura(std::move(container));
		}

		m_restoringAuras = false;
	}

	void GameUnitS::RestorePersistentCooldowns(const std::vector<PersistentCooldownData>& cooldowns)
	{
		for (const auto& data : cooldowns)
		{
			if (data.remainingMs == 0)
			{
				continue;
			}

			SetCooldown(data.spellId, data.remainingMs);
		}
	}

	void GameUnitS::NotifyManaUsed()
	{
		NotifyManaUsed(GetAsyncTimeMs());
	}

	void GameUnitS::NotifyManaUsed(const GameTime now)
	{
		// The casting rate starts now; everything before was regenerated at the previous rate
		SettleRegeneration(now);
		m_lastManaUse = now;

		// Replicate the casting rate and sync again exactly when the window ends, so clients
		// switch back to the normal rate in time
		UpdateRegenRateFields();
		m_regenCountdown.Cancel();
		ScheduleRegenSync();
	}

	void GameUnitS::OnParry()
	{
		if (!m_attackSwingCountdown.IsRunning())
		{
			return;
		}

		const auto& settings = GetCombatSettings();

		// Reset swing timer for main hand weapon
		const GameTime now = GetAsyncTimeMs();

		// Reduce attack time to parry_haste_min_swing_ms if it's higher
		const uint32 swingTime = GetAutoAttackTime(weapon_attack::BaseAttack);

		// This is the ideal time (we want to trigger the next attack swing in parry_haste_min_swing_ms from now on)
		const uint32 idealLastMainHand = now - swingTime + settings.parry_haste_min_swing_ms();

		// If last swing was even further in the past, we don't need to adjust anything. But if it was more recent, we adjust the timing so
		// that the next attack swing will trigger in at least parry_haste_min_swing_ms
		if (m_lastMainHand > idealLastMainHand)
		{
			m_lastMainHand = idealLastMainHand;
		}

		// Do the next swing
		TriggerNextAutoAttack();
	}

	void GameUnitS::OnDodge()
	{
		// Nothing to see here
	}

	void GameUnitS::OnBlock()
	{
		// Nothing to see here
	}

	void GameUnitS::TeleportOnMap(const Vector3 &position, const Radian &facing)
	{
		OnTeleporting();

		// Update position and facing
		Relocate(position, facing);

		// Notify net watcher
		if (m_netUnitWatcher)
		{
			m_netUnitWatcher->OnTeleport(m_worldInstance->GetMapId(), position, facing);
		}
	}

	void GameUnitS::Teleport(uint32 mapId, const Vector3 &position, const Radian &facing)
	{
		if (mapId == m_worldInstance->GetMapId())
		{
			TeleportOnMap(position, facing);
			return;
		}

		// To a different map. The unit stays as it is until there is a place for it.
		if (m_netUnitWatcher)
		{
			m_netUnitWatcher->OnTeleport(mapId, position, facing);
		}
		else
		{
			WLOG("Unit can not be teleported to different map!");
		}
	}

	void GameUnitS::ModifySpellMod(const SpellModifier &mod, const bool apply)
	{
		for (uint8 eff = 0; eff < 64; ++eff)
		{
			const uint64 mask = static_cast<uint64>(1) << eff;
			if (mod.mask & mask)
			{
				int32 val = 0;
				for (auto it = m_spellModsByOp[mod.op].begin(); it != m_spellModsByOp[mod.op].end(); ++it)
				{
					if (it->type == mod.type && it->mask & mask)
					{
						val += it->value;
					}
				}

				val += apply ? mod.value : -(mod.value);
				if (m_netUnitWatcher)
				{
					m_netUnitWatcher->OnSpellModChanged(mod.type, eff, mod.op, val);
				}
			}
		}

		if (apply)
		{
			m_spellModsByOp[mod.op].push_back(mod);
		}
		else
		{
			for (auto it = m_spellModsByOp[mod.op].begin(); it != m_spellModsByOp[mod.op].end(); ++it)
			{
				if (it->mask == mod.mask &&
					it->value == mod.value &&
					it->type == mod.type &&
					it->op == mod.op &&
					it->charged == mod.charged)
				{
					it = m_spellModsByOp[mod.op].erase(it);
					break;
				}
			}
		}
	}

	void GameUnitS::SetGmInvisible(const bool enable)
	{
		m_gmInvisible = enable;
		NotifyVisibilityChanged();
	}

	void GameUnitS::NotifyVisibilityChanged()
	{
		// Game master invisibility outranks every aura: an observing GM must never be revealed
		// by a stealth or invisibility aura being added, removed or interrupted.
		if (m_gmInvisible)
		{
			SetVisibility(unit_visibility::Off);
			return;
		}

		// Invisibility (ModVisibility) has priority over everything else and keeps its
		// original semantics: the unit is fully invisible except to game masters.
		if (HasAuraEffect(aura_type::ModVisibility))
		{
			SetVisibility(unit_visibility::Off);
			return;
		}

		// Stealth: visibility is evaluated per observer in CanBeSeenBy.
		if (HasAuraEffect(aura_type::ModStealth))
		{
			SetVisibility(unit_visibility::GroupStealth);
			return;
		}

		// Apply visibility change (this method is idempotent and does nothing if the value is already set)
		SetVisibility(unit_visibility::On);
	}

	int32 GameUnitS::GetTotalSpellMods(const SpellModType type, const SpellModOp op, const uint32 spellId) const
	{
		const auto *spell = GetProject().spells.getById(spellId);
		if (!spell)
		{
			return 0;
		}

		int32 total = m_castSpellMods ? m_castSpellMods->GetTotal(type, op, spell->familyflags()) : 0;

		// Get spell modifier by op list
		const auto list = m_spellModsByOp.find(op);
		if (list == m_spellModsByOp.end())
		{
			return total;
		}

		for (const auto &mod : list->second)
		{
			// Charged modifiers belong to the casts that noted them.
			if (mod.type != type || (mod.charged && m_castSpellMods))
			{
				continue;
			}

			if (const uint64 familyFlags = spell->familyflags(); familyFlags & mod.mask)
			{
				total += mod.value;
			}
		}

		return total;
	}

	void GameUnitS::ChatSay(const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText)
	{
		DoLocalChatMessage(IsPlayer() ? ChatType::Say : ChatType::UnitSay, message, localizedText);
	}

	void GameUnitS::ChatYell(const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText)
	{
		DoLocalChatMessage(IsPlayer() ? ChatType::Yell : ChatType::UnitYell, message, localizedText);
	}

	void GameUnitS::ChatEmote(const String& message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText)
	{
		DoLocalChatMessage(IsPlayer() ? ChatType::Emote : ChatType::UnitEmote, message, localizedText);
	}

	void GameUnitS::TextEmote(const proto::EmoteEntry& emote, const GameUnitS* target)
	{
		const bool isSelf = (target == this);
		const bool hasTarget = (target != nullptr && !isSelf);

		// Emotes without any chat template are animation-only.
		if (ComposeEmoteText(emote, LocaleIndex::enUS, GetName(), "", hasTarget, isSelf).empty())
		{
			return;
		}

		const auto position = GetPosition();
		constexpr float chatDistance = 50.0f;

		struct ChatPacket
		{
			std::vector<char> buffer;
			io::VectorSink<char> sink;
			game::OutgoingPacket packet;

			ChatPacket() : sink(buffer), packet(sink) {}
		};

		const String targetName = (target != nullptr) ? target->GetName() : "";
		const auto buildPacket = [this, &emote, &targetName, hasTarget, isSelf](const LocaleIndex locale) -> std::unique_ptr<ChatPacket>
		{
			const String text = ComposeEmoteText(emote, locale, GetName(), targetName, hasTarget, isSelf);

			auto result = std::make_unique<ChatPacket>();
			result->packet.Start(game::realm_client_packet::ChatMessage);
			result->packet
				<< io::write_packed_guid(GetGuid())
				<< io::write<uint8>(ChatType::TextEmote)
				<< io::write_range(text)
				<< io::write<uint8>(0)
				<< io::write<uint8>(0);
			result->packet.Finish();
			return result;
		};

		// Lazily built, one packet per distinct recipient locale.
		std::map<LocaleIndex, std::unique_ptr<ChatPacket>> byLocale;

		ForEachSubscriberInSight(
			[&](TileSubscriber& subscriber)
			{
				auto& unit = subscriber.GetGameUnit();
				const float distanceSquared = (unit.GetPosition() - position).GetSquaredLength();
				if (distanceSquared > chatDistance * chatDistance)
				{
					return;
				}

				auto& entry = byLocale[subscriber.GetLocale()];
				if (!entry)
				{
					entry = buildPacket(subscriber.GetLocale());
				}

				subscriber.SendPacket(entry->packet, entry->buffer);
			});
	}

	void GameUnitS::NotifyEmote(const uint32 emoteId)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::Emote);
		packet
			<< io::write_packed_guid(GetGuid())
			<< io::write<uint32>(emoteId);
		packet.Finish();

		ForEachSubscriberInSight(
			[&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer);
			});
	}

	void GameUnitS::NotifyPlaySpellVisual(const uint32 visualizationId, const uint8 visualEvent)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::PlaySpellVisual);
		packet
			<< io::write_packed_guid(GetGuid())
			<< io::write<uint32>(visualizationId)
			<< io::write<uint8>(visualEvent);
		packet.Finish();

		ForEachSubscriberInSight(
			[&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer);
			});
	}

	void GameUnitS::NotifyRootChanged()
	{
		const bool wasRooted = IsRooted();
		const bool isRooted = HasAuraEffect(aura_type::ModRoot);
		if (isRooted)
		{
			m_state |= unit_state::Rooted;
		}
		else
		{
			m_state &= ~unit_state::Rooted;
		}

		if (wasRooted && !isRooted)
		{
			// Remove rooted movement flag
			if (m_netUnitWatcher)
			{
				const uint32 ackId = GenerateAckId();

				// Expect ack opcode
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Root;
				change.apply = false;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);

				m_netUnitWatcher->OnRootChanged(false, ackId);
			}
			else
			{
				// Immediately unrooted because not player controlled.
				// Only clear the Rooted flag if no other CC effect is also using it.
				if (!IsStunned() && !IsSleeping() && !IsFeared() && !IsDisoriented())
				{
					m_movementInfo.movementFlags &= ~movement_flags::Rooted;
				}
				// Root lifted — resume CC wander if controller is still active
				if (IsUnderForcedMovement())
					m_ccMovementController->OnWanderTick();
			}
		}
		else if (!wasRooted && isRooted)
		{
			// Entering a crowd-control state interrupts auras flagged to break on crowd control.
			if (!m_restoringAuras)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::CrowdControl);
			}

			// Stop unit movement immediately
			m_mover->StopMovement();

			if (m_netUnitWatcher && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();

				// Expect ack opcode
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Root;
				change.apply = true;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);

				m_netUnitWatcher->OnRootChanged(true, ackId);
			}
			else if (m_netUnitWatcher)
			{
				// Player under a persisted root at login: bake the Rooted movement flag into the
				// server-side movement info so it is carried by the spawn packet. No client ack is
				// expected here (the client can't ack for a unit it hasn't spawned yet, which would
				// trip the ack-timeout anti-cheat kick).
				m_movementInfo.movementFlags |= movement_flags::Rooted;
			}
			else
			{
				// Immediately rooted because not player controlled.
				m_movementInfo.movementFlags |= movement_flags::Rooted;
				// If the current victim is already out of melee reach, clear the visual target
				// now. UpdateVictim will restore it when a target steps into range or root expires.
				if (const auto victim = m_victim.lock())
				{
					const float reach = GetMeleeReach() + victim->GetMeleeReach();
					const float dist = (GetPosition() - victim->GetPosition()).GetLength();
					if (dist > reach)
					{
						Set<uint64>(object_fields::TargetUnit, 0);
					}
				}
				// Root applied — CC controller will pause via suppression check
			}
		}
	}

	void GameUnitS::NotifyStunChanged()
	{
		const bool wasStunned = IsStunned();
		const bool isStunned = (m_stunCount > 0);
		if (isStunned)
			m_state |= unit_state::Stunned;
		else
			m_state &= ~unit_state::Stunned;

		if (wasStunned && !isStunned)
		{
			if (m_netUnitWatcher)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Stun;
				change.apply = false;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnStunChanged(false, ackId);
			}
			else
			{
				// Only clear the Rooted movement flag if no other CC effect or root aura
				// is still keeping this unit suppressed.  If a real root aura is active,
				// removing the stun must not un-root the unit.
				if (!IsSleeping() && !IsFeared() && !IsDisoriented() && !HasAuraEffect(aura_type::ModRoot))
				{
					m_movementInfo.movementFlags &= ~movement_flags::Rooted;
				}
				// Stun lifted — resume CC wander if controller is still active
				if (IsUnderForcedMovement())
					m_ccMovementController->OnWanderTick();
			}
		}
		else if (!wasStunned && isStunned)
		{
			// Entering a crowd-control state interrupts auras flagged to break on crowd control.
			if (!m_restoringAuras)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::CrowdControl);
			}

			// A stun interrupts any spell the unit is currently casting or channeling
			// unless that spell is explicitly usable while stunned.
			InterruptCastDueToControlEffect();

			if (m_mover) m_mover->StopMovement();
			if (m_netUnitWatcher && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Stun;
				change.apply = true;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnStunChanged(true, ackId);
			}
			else if (m_netUnitWatcher)
			{
				// Player under a persisted stun at login: bake the Rooted movement flag into the
				// spawn packet directly instead of expecting an un-ackable client ack.
				m_movementInfo.movementFlags |= movement_flags::Rooted;
			}
			else
			{
				m_movementInfo.movementFlags |= movement_flags::Rooted;
				// Stun applied — clear target and let combat AI restore it on recovery.
				SetTarget(0);
				// CC controller will pause via OnWanderTick suppression check
			}
		}
	}

	void GameUnitS::NotifySleepChanged()
	{
		const bool wasSleeping = IsSleeping();
		const bool isSleeping = (m_sleepCount > 0);
		if (isSleeping)
			m_state |= unit_state::Sleeping;
		else
			m_state &= ~unit_state::Sleeping;

		if (wasSleeping && !isSleeping)
		{
			if (m_netUnitWatcher)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Sleep;
				change.apply = false;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnSleepChanged(false, ackId);
			}
			else
			{
				// Only clear the Rooted movement flag if no other CC effect or root aura
				// is still keeping this unit suppressed.
				if (!IsStunned() && !IsFeared() && !IsDisoriented() && !HasAuraEffect(aura_type::ModRoot))
				{
					m_movementInfo.movementFlags &= ~movement_flags::Rooted;
				}
				// Sleep lifted — resume CC wander if controller is still active
				if (IsUnderForcedMovement())
					m_ccMovementController->OnWanderTick();
			}
		}
		else if (!wasSleeping && isSleeping)
		{
			// Entering a crowd-control state interrupts auras flagged to break on crowd control.
			if (!m_restoringAuras)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::CrowdControl);
			}

			// Falling asleep interrupts any spell the unit is currently casting or channeling
			// unless that spell is explicitly usable while sleeping.
			InterruptCastDueToControlEffect();

			if (m_mover) m_mover->StopMovement();
			if (m_netUnitWatcher && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Sleep;
				change.apply = true;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnSleepChanged(true, ackId);
			}
			else if (m_netUnitWatcher)
			{
				// Player under a persisted sleep at login: bake the Rooted movement flag into the
				// spawn packet directly instead of expecting an un-ackable client ack.
				m_movementInfo.movementFlags |= movement_flags::Rooted;
			}
			else
			{
				m_movementInfo.movementFlags |= movement_flags::Rooted;
				// Sleep applied — clear target and let combat AI restore it on recovery.
				SetTarget(0);
				// CC controller will pause via suppression check
			}
		}
	}

	void GameUnitS::NotifyFearChanged()
	{
		const bool wasFeared = IsFeared();
		const bool isFeared = (m_fearCount > 0);
		if (isFeared)
			m_state |= unit_state::Feared;
		else
			m_state &= ~unit_state::Feared;

		if (wasFeared && !isFeared)
		{
			if (m_netUnitWatcher)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Fear;
				change.apply = false;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnFearChanged(false, ackId);
			}
			else
			{
				// Only clear the Rooted movement flag if no other CC or root aura still
				// requires movement suppression.
				if (!IsStunned() && !IsSleeping() && !IsDisoriented() && !HasAuraEffect(aura_type::ModRoot))
				{
					m_movementInfo.movementFlags &= ~movement_flags::Rooted;
				}
				// Fear removed — stop CC movement; re-start for disorient if still active
				StopCCMovement();
				if (IsDisoriented())
					StartCCMovement();
			}
		}
		else if (!wasFeared && isFeared)
		{
			// Entering a crowd-control state interrupts auras flagged to break on crowd control.
			if (!m_restoringAuras)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::CrowdControl);
			}

			// Fear interrupts any spell the unit is currently casting or channeling
			// unless that spell is explicitly usable while feared.
			InterruptCastDueToControlEffect();

			if (m_mover) m_mover->StopMovement();
			if (m_netUnitWatcher && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Fear;
				change.apply = true;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnFearChanged(true, ackId);
			}
			else if (m_netUnitWatcher)
			{
				// Player under a persisted fear at login. Unlike a feared NPC (which is driven by
				// the server-side CC wander and is NOT rooted), a feared player carries the Rooted
				// movement flag client-side — the fear ack path requires it, and the client drives
				// its own feared movement. Bake that flag into the spawn packet and skip both the
				// un-ackable ack round-trip and the NPC-only CC wander controller.
				m_movementInfo.movementFlags |= movement_flags::Rooted;
			}
			else
			{
				// NOTE: Do NOT set movement_flags::Rooted for fear. Feared NPCs wander
				// randomly via CCMovementController — setting Rooted here would suppress
				// the wander countdown immediately (IsRooted() is checked inside
				// CCMovementController::Start/OnWanderTick).
				// Clear the visual target so the unit no longer appears to be targeting anyone.
				SetTarget(0);
				// Fear applied — start CC movement (fear has higher priority)
				StartCCMovement();
			}
		}
	}

	void GameUnitS::NotifyDisorientChanged()
	{
		const bool wasDisoriented = IsDisoriented();
		const bool isDisoriented = (m_disorientCount > 0);
		if (isDisoriented)
			m_state |= unit_state::Disoriented;
		else
			m_state &= ~unit_state::Disoriented;

		if (wasDisoriented && !isDisoriented)
		{
			if (m_netUnitWatcher)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Disorient;
				change.apply = false;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnDisorientChanged(false, ackId);
			}
			else
			{
				// Only clear the Rooted movement flag if no other CC or root aura still
				// requires movement suppression.
				if (!IsStunned() && !IsSleeping() && !IsFeared() && !HasAuraEffect(aura_type::ModRoot))
				{
					m_movementInfo.movementFlags &= ~movement_flags::Rooted;
				}
				// Disorient removed — stop CC movement; re-start for fear if still active
				StopCCMovement();
				if (IsFeared())
					StartCCMovement();
			}
		}
		else if (!wasDisoriented && isDisoriented)
		{
			// Entering a crowd-control state interrupts auras flagged to break on crowd control.
			if (!m_restoringAuras)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::CrowdControl);
			}

			if (m_mover) m_mover->StopMovement();
			if (m_netUnitWatcher && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = MovementChangeType::Disorient;
				change.apply = true;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);
				m_netUnitWatcher->OnDisorientChanged(true, ackId);
			}
			else if (m_netUnitWatcher)
			{
				// Player under a persisted disorient at login. As with fear, a disoriented player
				// carries the Rooted movement flag client-side (the disorient ack path requires it)
				// while the client drives its own movement. Bake the flag into the spawn packet and
				// skip both the un-ackable ack round-trip and the NPC-only CC wander controller.
				m_movementInfo.movementFlags |= movement_flags::Rooted;
			}
			else
			{
				// NOTE: Do NOT set movement_flags::Rooted for disorient. Disoriented NPCs
				// wander via CCMovementController — Rooted flag would suppress the wander.
				// Clear the visual target so the unit no longer appears to be targeting anyone.
				SetTarget(0);
				// Disorient applied — start CC movement only if not already active (fear takes priority)
				if (!IsUnderForcedMovement())
					StartCCMovement();
			}
		}
	}

	bool GameUnitS::IsUnderForcedMovement() const
	{
		return m_ccMovementController && m_ccMovementController->IsActive();
	}

	void GameUnitS::StartCCMovement()
	{
		if (m_ccMovementController)
			m_ccMovementController->Start();
	}

	void GameUnitS::StopCCMovement()
	{
		if (m_ccMovementController)
			m_ccMovementController->Stop();
	}

	bool GameUnitS::CanUseWeapon(WeaponAttack attackType)
	{
		// TODO: Implement weapon usage checks
		return true;
	}

	void GameUnitS::DoLocalChatMessage(ChatType type, const String &message, const google::protobuf::RepeatedPtrField<proto::LocalizedString>* localizedText)
	{
		auto position = GetPosition();
		float chatDistance = 0.0f;
		switch (type)
		{
		case ChatType::Say:
		case ChatType::UnitSay:
			chatDistance = SayRange;
			break;
		case ChatType::Yell:
		case ChatType::UnitYell:
			chatDistance = YellRange;
			break;
		case ChatType::Emote:
		case ChatType::UnitEmote:
			chatDistance = EmoteRange;
			break;
		default:
			return;
		}

		// TODO: Flags
		constexpr uint8 flags = 0;

		const bool isUnitChat = (type == ChatType::UnitSay || type == ChatType::UnitYell || type == ChatType::UnitEmote);

		// Serializes one chat packet for an already-localized message. The buffer and packet are
		// bundled so their addresses stay stable (the packet's sink references the buffer).
		struct ChatPacket
		{
			std::vector<char> buffer;
			io::VectorSink<char> sink;
			game::OutgoingPacket packet;

			ChatPacket() : sink(buffer), packet(sink) {}
		};

		const auto buildPacket = [this, type, flags, isUnitChat](const String& text, const LocaleIndex locale) -> std::unique_ptr<ChatPacket>
		{
			auto result = std::make_unique<ChatPacket>();
			result->packet.Start(game::realm_client_packet::ChatMessage);
			result->packet
				<< io::write_packed_guid(GetGuid())
				<< io::write<uint8>(type)
				<< io::write_range(text)
				<< io::write<uint8>(0)
				<< io::write<uint8>(flags);

			// Add speaker name for unit chat events, as the recipient's client shows it elsewhere
			if (isUnitChat)
			{
				result->packet << io::write_dynamic_range<uint8>(GetLocalizedName(locale));
			}

			result->packet.Finish();
			return result;
		};

		// When nothing in the packet depends on the locale (e.g. player chat) fall back to a single shared
		// packet that is broadcast to every recipient - the common, cheap path.
		const bool hasLocalizedText = (localizedText != nullptr && !localizedText->empty());
		const bool localize = hasLocalizedText || isUnitChat;

		std::unique_ptr<ChatPacket> shared;
		if (!localize)
		{
			shared = buildPacket(message, LocaleIndex::enUS);
		}

		// Lazily built, one packet per distinct recipient locale.
		std::map<LocaleIndex, std::unique_ptr<ChatPacket>> byLocale;

		ForEachSubscriberInSight(
			[&](TileSubscriber &subscriber)
			{
				auto &unit = subscriber.GetGameUnit();
				const float distanceSquared = (unit.GetPosition() - position).GetSquaredLength();
				if (distanceSquared > chatDistance * chatDistance)
				{
					return;
				}

				ChatPacket* packet = shared.get();
				if (localize)
				{
					const LocaleIndex locale = subscriber.GetLocale();
					auto& entry = byLocale[locale];
					if (!entry)
					{
						entry = buildPacket(hasLocalizedText ? GetLocalizedString(message, *localizedText, locale) : message, locale);
					}
					packet = entry.get();
				}

				subscriber.SendPacket(packet->packet, packet->buffer);
			});
	}

	void GameUnitS::SetVictim(const std::shared_ptr<GameUnitS> &victim)
	{
		m_victimSignals.disconnect();

		// The remembered swing outcome describes a swing against the previous victim, so the first
		// swing against this one has to be reported again even if it fails the same way.
		OnAttackSwingEvent(attack_swing_event::Unknown);

		m_victim = victim;

		if (victim)
		{
			m_victimSignals += {
				victim->killed.connect(this, &GameUnitS::VictimKilled),
				victim->despawned.connect(this, &GameUnitS::VictimDespawned),
			};
		}
	}

	void GameUnitS::VictimKilled(GameUnitS *killer)
	{
		StopAttack();
	}

	void GameUnitS::VictimDespawned(GameObjectS &)
	{
		StopAttack();
	}

	float GameUnitS::MeleeMissChance(const GameUnitS &victim, weapon_attack::Type attackType, int32 skillDiff, uint32 spellId) const
	{
		const proto::SpellEntry *spell = spellId ? m_project.spells.getById(spellId) : nullptr;
		// TODO: Check for can't miss attribute on spell and if if it can't miss, return 0.0f

		float missChance = victim.GetUnitMissChance();

		// Level difference penalty - use defense/weapon skill difference
		if (skillDiff < 0)
		{
			// Negative skill diff means victim has higher defense than attacker's weapon skill
			// Each point of skill diff increases miss chance
			if (skillDiff > -10)
			{
				// Small skill difference: 0.1% per point
				missChance += -skillDiff * 0.1f;
			}
			else
			{
				// Large skill difference: 0.1% for first 10 points, then 0.4% per additional point
				missChance += 1.0f + (-skillDiff - 10) * 0.4f;
			}
		}

		// Dual wield penalty (additional 19% miss chance)
		if (!spellId && HasUsableOffhandWeapon() && attackType == weapon_attack::OffhandAttack)
		{
			missChance += 19.0f;
		}

		// Apply hit rating bonus (reduces miss chance)
		// TODO: Implement hit rating from gear
		float hitRatingBonus = 0.0f;
		missChance -= hitRatingBonus;

		return std::min(std::max(missChance, 0.0f), 100.0f);
	}

	float GameUnitS::GetBaseMeleeCritChance() const
	{
		// Base crit chance plus the class's attribute contribution (e.g. 1% per 1.5 Finesse above 20)
		float critChance = 5.0f; // Base 5%
		critChance += GetMeleeCritChanceFromAttributes();

		return critChance;
	}

	float GameUnitS::GetAutoAttackCritMultiplier() const
	{
		return std::max(1.0f, GetCombatSettings().melee_crit_multiplier() + GetCritDamageBonus() / 100.0f);
	}

	float GameUnitS::GetBaseSpellCritChance() const
	{
		// The same base chance spell effects roll against before per-spell talent modifiers.
		return GetCombatSettings().spell_default_crit_chance() + GetSpellCritChanceFromAttributes();
	}

	float GameUnitS::GetManaRegenPerFiveSeconds() const
	{
		return GetPowerRegenPerSecond(power_type::Mana, false) * 5.0f;
	}

	float GameUnitS::GetCastingManaRegenPercent() const
	{
		return Clamp(GetCombatSettings().casting_mana_regen_percent() + m_castingManaRegenPctBonus, 0.0f, 100.0f);
	}

	float GameUnitS::GetCastingManaRegenPerFiveSeconds() const
	{
		return GetPowerRegenPerSecond(power_type::Mana, true) * 5.0f;
	}

	void GameUnitS::UpdateCombatStatFields()
	{
		Set<float>(object_fields::SpellDamage, GetCalculatedModifierValue(unit_mods::SpellDamage));
		Set<float>(object_fields::SpellHealing, GetCalculatedModifierValue(unit_mods::HealingDone));
		Set<float>(object_fields::SpellCritChance, Clamp(GetBaseSpellCritChance(), 0.0f, 100.0f));
		Set<float>(object_fields::MeleeCritChance, Clamp(GetBaseMeleeCritChance() + m_meleeCritChanceBonus, 0.0f, 100.0f));
		UpdateRegenRateFields();
	}

	void GameUnitS::UpdateRegenRateFields()
	{
		// Mana is replicated as its normal and its casting rate: the owning client tracks the five
		// second rule itself. Health and rage are replicated as the rate right now (combat aware).
		Set<float>(object_fields::ManaRegen, GetManaRegenPerFiveSeconds());
		Set<float>(object_fields::ManaRegenCasting, GetCastingManaRegenPerFiveSeconds());
		const bool healthRegenerates = m_regenActive && GetAsyncTimeMs() >= m_healthRegenPausedUntil;
		Set<float>(object_fields::HealthRegen, healthRegenerates ? GetHealthRegenPerSecond() * 5.0f : 0.0f);

		const bool casting = IsInFiveSecondRule(GetAsyncTimeMs());
		for (uint8 type = power_type::Mana; type <= power_type::Energy; ++type)
		{
			const float rate = m_regenActive ? GetPowerRegenPerSecond(static_cast<PowerType>(type), casting) : 0.0f;
			Set<float>(object_fields::PowerRegen + type, rate * 5.0f);
		}
	}

	bool GameUnitS::IsInFiveSecondRule(const GameTime now) const
	{
		return m_lastManaUse != 0 && now < m_lastManaUse + GetCombatSettings().five_second_rule_ms();
	}

	float GameUnitS::CriticalHitChance(const GameUnitS &victim, weapon_attack::Type attackType) const
	{
		float critChance = GetBaseMeleeCritChance();

		// Add weapon skill contribution if applicable
		// TODO: Add weapon skill bonuses when equipment system is implemented

		// Level difference penalty (lower chance to crit higher level targets)
		int32 levelDiff = static_cast<int32>(victim.GetLevel()) - static_cast<int32>(GetLevel());
		if (levelDiff > 0)
		{
			critChance -= levelDiff * 0.2f;
		}

		// Apply crit chance modifiers from talents/buffs
		critChance += GetTotalSpellMods(spell_mod_type::Flat, spell_mod_op::CritChance, 0);
		critChance *= (1.0f + GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::CritChance, 0) / 100.0f);

		// Flat melee crit bonus from ModMeleeCritChance auras. Spell mods pass spell id 0 here and
		// never match, so this is how such talents reach auto-attacks.
		critChance += m_meleeCritChanceBonus;

		// The victim's own vulnerability (ModCritChanceTaken), added after the attacker's
		// percentage modifiers so a sitting target is not made *more* vulnerable by the
		// attacker's crit talents. This single site covers the whole melee attack table.
		critChance += victim.GetCritChanceTakenBonus();

		return std::max(0.0f, std::min(critChance, 100.0f));
	}

	float GameUnitS::DodgeChance() const
	{
		// Every unit can dodge melee attacks. The base chance is configurable via combat settings.
		float dodgeChance = GetCombatSettings().base_dodge_chance();

		// Add the class's attribute contribution (e.g. 1% per 2.5 Instinct above 20)
		dodgeChance += GetDodgeChanceFromAttributes();

		// Add flat dodge chance bonus from auras (ModDodgeChance), treated as percent.
		dodgeChance += m_dodgeChanceBonus;

		// Add dodge rating when equipment system is implemented
		// TODO: Add equipment dodge rating

		return std::max(0.0f, std::min(dodgeChance, 100.0f));
	}

	float GameUnitS::ParryChance() const
	{
		if (!CanParry())
			return 0.0f;

		// Base parry chance (only available with certain weapon types)
		float parryChance = 5.0f;

		// TODO: Apply parry rating from equipment when implemented

		return std::max(0.0f, std::min(parryChance, 100.0f));
	}

	float GameUnitS::BlockChance() const
	{
		if (!CanBlock())
			return 0.0f;

		// Base block chance (only available when equipped with a shield)
		float blockChance = 5.0f;

		// TODO: Apply block rating from shield when equipment system is implemented

		return std::max(0.0f, std::min(blockChance, 100.0f));
	}

	float GameUnitS::GetBlockValue() const
	{
		// Base unit only accounts for item-sourced block value (e.g. shields). Players add
		// per-class attribute scaling on top via the GamePlayerS override.
		return std::max(0.0f, GetCalculatedModifierValue(unit_mods::BlockValue));
	}

	float GameUnitS::CriticalBlockChance() const
	{
		if (!CanCriticalBlock())
		{
			return 0.0f;
		}

		return std::max(0.0f, std::min(GetCombatSettings().base_critical_block_chance(), 100.0f));
	}

	bool GameUnitS::CanBlockAttackFrom(const GameObjectS& attacker) const
	{
		// Attacks landing inside the rear cone behind the defender cannot be blocked or parried.
		const float rearConeDeg = std::max(0.0f, std::min(GetCombatSettings().defense_block_rear_cone_degrees(), 360.0f));
		const float frontArcDeg = 360.0f - rearConeDeg;
		constexpr float degToRad = 3.1415926535f / 180.0f;
		return IsInArc(attacker.GetPosition(), Radian(frontArcDeg * degToRad));
	}

	BlockResult GameUnitS::RollMeleeBlock(const GameUnitS& attacker, const SpellSchool school, const uint32 incomingDamage) const
	{
		BlockResult result;

		// Only physical attacks can be blocked.
		if (school != spell_school::Normal || incomingDamage == 0)
		{
			return result;
		}

		if (!CanBlock())
		{
			return result;
		}

		// Can't block attacks coming from behind.
		if (!CanBlockAttackFrom(attacker))
		{
			return result;
		}

		std::uniform_real_distribution<float> chanceDist(0.0f, 100.0f);
		if (chanceDist(randomGenerator) >= BlockChance())
		{
			return result;  // failed the block chance roll
		}

		result.blocked = true;

		float blockValue = GetBlockValue();

		// Roll for a critical block (increased block amount).
		if (CanCriticalBlock() && chanceDist(randomGenerator) < CriticalBlockChance())
		{
			result.critical = true;
			blockValue *= GetCombatSettings().critical_block_multiplier();
		}

		const uint32 blockAmount = static_cast<uint32>(std::max(0.0f, blockValue));
		result.blockedAmount = std::min(blockAmount, incomingDamage);
		return result;
	}

	void GameUnitS::NotifyCanBlock(const bool gainedEffect)
	{
		// If true, we take a shortcut: We simply trust the caller that the effect was gained and apply it instead of iterating over each aura effect
		if (gainedEffect)
		{
			m_combatCapabilities |= combat_capabilities::CanBlock;
			return;
		}

		// Effect was removed: Check if there is still one effect left and if so, ensure the CanBlock flag is set. Otherwise ensure its removed.
		if (HasSpellEffect(spell_effects::Block))
		{
			m_combatCapabilities |= combat_capabilities::CanBlock;
		}
		else
		{
			m_combatCapabilities &= ~combat_capabilities::CanBlock;
		}
	}

	void GameUnitS::NotifyCanParry(const bool gainedEffect)
	{
		// If true, we take a shortcut: We simply trust the caller that the effect was gained and apply it instead of iterating over each aura effect
		if (gainedEffect)
		{
			m_combatCapabilities |= combat_capabilities::CanParry;
			return;
		}

		// Effect was removed: Check if there is still one effect left and if so, ensure the CanParry flag is set. Otherwise ensure its removed.
		if (HasSpellEffect(spell_effects::Parry))
		{
			m_combatCapabilities |= combat_capabilities::CanParry;
		}
		else
		{
			m_combatCapabilities &= ~combat_capabilities::CanParry;
		}
	}

	void GameUnitS::NotifyCanDodge(const bool gainedEffect)
	{
		// If true, we take a shortcut: We simply trust the caller that the effect was gained and apply it instead of iterating over each aura effect
		if (gainedEffect)
		{
			m_combatCapabilities |= combat_capabilities::CanDodge;
			return;
		}

		// Effect was removed: Check if there is still one effect left and if so, ensure the CanDodge flag is set. Otherwise ensure its removed.
		if (HasSpellEffect(spell_effects::Dodge))
		{
			m_combatCapabilities |= combat_capabilities::CanDodge;
		}
		else
		{
			m_combatCapabilities &= ~combat_capabilities::CanDodge;
		}
	}

	void GameUnitS::NotifyCanCriticalBlock(const bool gainedEffect)
	{
		// If true, we take a shortcut: We simply trust the caller that the effect was gained and apply it instead of iterating over each spell effect
		if (gainedEffect)
		{
			m_combatCapabilities |= combat_capabilities::CanCriticalBlock;
			return;
		}

		// Effect was removed: Check if there is still one effect left and if so, ensure the CanCriticalBlock flag is set. Otherwise ensure its removed.
		if (HasSpellEffect(spell_effects::CriticalBlock))
		{
			m_combatCapabilities |= combat_capabilities::CanCriticalBlock;
		}
		else
		{
			m_combatCapabilities &= ~combat_capabilities::CanCriticalBlock;
		}
	}

	void GameUnitS::NotifyCanDualWield(const bool gainedEffect)
	{
		// If true, we take a shortcut: We simply trust the caller that the effect was gained and apply it instead of iterating over each spell effect
		if (gainedEffect)
		{
			m_canDualWield = true;
			return;
		}

		// Effect was removed: Re-evaluate based on whether any DualWield spell effect remains.
		m_canDualWield = HasSpellEffect(spell_effects::DualWield);
	}

	float GameUnitS::GetUnitMissChance() const
	{
		// Base miss chance is 5%
		float miss_chance = 5.0f;

		// Players gain additional miss chance from defense rating
		if (IsPlayer())
		{
			// TODO: Add miss chance from defense rating when implemented
		}

		return miss_chance;
	}

	bool GameUnitS::HasUsableOffhandWeapon() const
	{
		return false;
	}

	bool GameUnitS::CanDualWield() const noexcept
	{
		return m_canDualWield;
	}
	
	int32 GameUnitS::GetMaxSkillValueForLevel(uint32 level) const
	{
		return 5 * level;
	}

	MeleeAttackOutcome GameUnitS::RollMeleeOutcomeAgainst(GameUnitS &victim, const WeaponAttack attackType) const
	{
		const auto& settings = GetCombatSettings();

		// TODO: Add check for melee immunity

		const int32 attackerMaxSkillValueForLevel = GetMaxSkillValueForLevel(GetLevel());
		const int32 victimMaxSkillValueForLevel = GetMaxSkillValueForLevel(victim.GetLevel());

		// TODO: Get actual skill values. For now they are considered both at maximum for the respective level
		const int32 attackerWeaponSkill = attackerMaxSkillValueForLevel;
		const int32 victimDefenseSkill = victimMaxSkillValueForLevel;

		// Calculate miss chance
		const float missChance = MeleeMissChance(victim, attackType, attackerWeaponSkill - victimDefenseSkill, 0);

		// The order of combat table is:
		// 1. Miss
		// 2. Dodge
		// 3. Parry
		// 4. Block (only reduces damage, doesn't prevent hit)
		// 5. Glancing blow (only happens when attacking higher level mobs)
		// 6. Critical strike
		// 7. Crushing blow (only happens when attacking lower level mobs)
		// 8. Normal hit

		std::uniform_real_distribution chanceDistribution(0.0f, 100.0f);
		const float roll = chanceDistribution(randomGenerator);
		float chance = missChance;

		// Check for miss
		if (roll < chance)
		{
			return MeleeAttackOutcome::Miss;
		}

		// A unit which is stunned or sleeping is incapacitated and can neither dodge nor parry incoming attacks.
		const bool victimCanReact = !victim.IsStunned() && !victim.IsSleeping();

		// Check for dodge (only if target is facing attacker and able to react)
		if (victimCanReact && victim.IsFacingTowards(*this))
		{
			const float dodgeChance = victim.DodgeChance();
			chance += dodgeChance;

			if (roll < chance)
			{
				return MeleeAttackOutcome::Dodge;
			}
		}

		// Check for parry (only if target is facing attacker, able to react and has a weapon)
		if (victimCanReact && victim.IsFacingTowards(*this) && victim.CanParry())
		{
			const float parryChance = victim.ParryChance();
			chance += parryChance;

			if (roll < chance)
			{
				return MeleeAttackOutcome::Parry;
			}
		}

		// Check for glancing blow (only happens when attacking higher level targets)
		if (GetLevel() <= victim.GetLevel())
		{
			float glancingChance = settings.glancing_base_chance() + (victim.GetLevel() - GetLevel()) * settings.glancing_chance_per_level();
			glancingChance = std::min(glancingChance, settings.glancing_max_chance());

			chance += glancingChance;
			if (roll < chance)
			{
				return MeleeAttackOutcome::Glancing;
			}
		}

		// Check for critical strike
		const float critChance = CriticalHitChance(victim, attackType);
		chance += critChance;

		if (roll < chance)
		{
			return MeleeAttackOutcome::Crit;
		}

		// Check for crushing blow (only happens when attacker is significantly higher level)
		if (GetLevel() >= victim.GetLevel() + static_cast<int32>(settings.crushing_level_threshold()))
		{
			float crushingChance = settings.crushing_base_chance() + (GetLevel() - victim.GetLevel() - 3) * settings.crushing_chance_per_level();
			crushingChance = std::min(crushingChance, settings.crushing_max_chance());

			chance += crushingChance;
			if (roll < chance)
			{
				return MeleeAttackOutcome::Crushing;
			}
		}

		return MeleeAttackOutcome::Normal;
	}

	bool GameUnitS::HasAuraEffect(const AuraType type) const
	{
		for (const std::shared_ptr<AuraContainer> &aura : m_auras)
		{
			if (!aura->IsApplied())
			{
				continue;
			}

			if (aura->HasEffect(type))
			{
				return true;
			}
		}

		return false;
	}

	bool GameUnitS::HasSpellEffect(const SpellEffect type) const
	{
		for (const auto &spell : m_spells)
		{
			if (SpellHasEffect(*spell, type) && MeetsWeaponRequirement(*spell))
			{
				return true;
			}
		}

		return false;
	}

	void GameUnitS::StartAttack(const std::shared_ptr<GameUnitS> &victim)
	{
		ASSERT(victim);

		if (IsAttacking(victim))
		{
			return;
		}

		if (!victim->CanBeSeenBy(*this))
		{
			return;
		}

		SetTarget(victim ? victim->GetGuid() : 0);
		if (!UnitCanAttack(*victim))
		{
			// Unit is ourselves or friendly, so we won't attack
			StopAttack();
			return;
		}

		SetVictim(victim);

		const GameTime now = GetAsyncTimeMs();

		// Notify subscribers in sight
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::Protocol::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::AttackStart);
		packet << io::write_packed_guid(GetGuid()) << io::write_packed_guid(victim->GetGuid()) << io::write<GameTime>(now);
		packet.Finish();

		// Notify all subscribers
		ForEachSubscriberInSight([&packet, &buffer](TileSubscriber &subscriber)
								 { subscriber.SendPacket(packet, buffer); });

		// Attacking
		AddFlag<uint32>(object_fields::Flags, unit_flags::Attacking);

		// Trigger next attack swing
		TriggerNextAutoAttack();

		// Assisting pets join the attack. A player's target is remembered even before it has pets.
		if (PetManager* pets = IsPlayer() ? &GetPets() : m_pets.get())
		{
			pets->OnOwnerAttack(*victim);
		}
	}

	void GameUnitS::StopAttack()
	{
		m_attackSwingCountdown.Cancel();
		m_offhandSwingCountdown.Cancel();
		SetVictim(nullptr);

		// No longer attacking
		RemoveFlag<uint32>(object_fields::Flags, unit_flags::Attacking);

		const GameTime now = GetAsyncTimeMs();

		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::Protocol::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::AttackStop);
		packet << io::write_packed_guid(GetGuid()) << io::write<GameTime>(now);
		packet.Finish();

		// Notify all subscribers
		ForEachSubscriberInSight([&packet, &buffer](TileSubscriber &subscriber)
								 { subscriber.SendPacket(packet, buffer); });
	}

	const proto::CombatSettings& GameUnitS::GetCombatSettings() const
	{
		return m_project.combatSettings;
	}

	void GameUnitS::SetTarget(uint64 targetGuid)
	{
		auto victim = m_victim.lock();
		Set<uint64>(object_fields::TargetUnit, targetGuid);

		if (targetGuid == 0)
		{
			// No target, so stop attacking
			StopAttack();
			return;
		}

		if (victim && victim->GetGuid() == targetGuid)
		{
			// Target is already the victim, so nothing to do
			return;
		}

		GameObjectS *object = GetWorldInstance()->FindObjectByGuid(targetGuid);
		if (!object || !object->IsUnit())
		{
			StopAttack();
			return;
		}

		if (UnitIsFriendly(object->AsUnit()))
		{
			StopAttack();
		}
		else
		{
			if (IsAttacking())
			{
				SetVictim(std::dynamic_pointer_cast<GameUnitS>(object->shared_from_this()));
			}
		}
	}

	void GameUnitS::SetInCombat(bool inCombat, bool pvp)
	{
		// Health and rage regenerate differently in combat, and Vigor does not regenerate at all
		if (inCombat != IsInCombat())
		{
			SettleRegeneration();
			OnCombatStateChanging(inCombat);
		}

		struct RegenRatesUpdate
		{
			GameUnitS& unit;
			const bool changed;
			~RegenRatesUpdate()
			{
				if (changed)
				{
					unit.UpdateRegenRateFields();
					unit.ScheduleRegenSync();
				}
			}
		} regenRatesUpdate{ *this, inCombat != IsInCombat() };

		if (inCombat)
		{
			// Detect the transition into combat so interrupt auras only fire when actually entering
			// combat, not on every refresh while already in combat.
			const bool wasInCombat = IsInCombat();

			AddFlag<uint32>(object_fields::Flags, unit_flags::InCombat);
			if (pvp)
			{
				// 6 seconds pvp combat duration
				m_pvpCombatCountdown.SetEnd(GetAsyncTimeMs() + (constants::OneSecond * 6));
			}

			if (!wasInCombat)
			{
				RemoveAurasByInterrupt(spell_aura_interrupt_flags::EnterCombat);

				if (pvp)
				{
					RemoveAurasByInterrupt(spell_aura_interrupt_flags::EnterPvPCombat);
				}
			}
		}
		else
		{
			RemoveFlag<uint32>(object_fields::Flags, unit_flags::InCombat);
			m_pvpCombatCountdown.Cancel();
		}

		// Pet combat is the owner's combat: a player owner is in combat while one of its pets is.
		// (A creature owner's combat flag belongs to its AI, which NotifyPetOwnerOfAttacker drives.)
		// Only real pets: other owned units (Summon effect adds) leave their owner alone.
		if (regenRatesUpdate.changed && GetOwnerGuid() != 0 && m_worldInstance)
		{
			GameUnitS* owner = m_worldInstance->FindByGuid<GameUnitS>(GetOwnerGuid());
			if (owner && owner != this && owner->IsPlayer() && owner->FindPets() && owner->FindPets()->HasPet(*this))
			{
				if (inCombat)
				{
					owner->SetInCombat(true, pvp);
				}
				else
				{
					owner->LeaveCombatIfIdle();
				}
			}
		}
	}

	float GameUnitS::GetMeleeAttackReach() const
	{
		return GetMeleeReach();
	}

	float GameUnitS::GetMeleeReach() const
	{
		// Base melee range is 2.0 yards
		float reach = 2.0f;

		// Add unit's bounding radius (approximated from unit scale)
		// A player's scale is the height picked in character creation, which is cosmetic only.
		reach += (IsPlayer() ? 1.0f : Get<float>(object_fields::Scale)) * 0.5f;

		return reach;
	}

	bool GameUnitS::IsInLineOfSightOf(const GameUnitS& other)
	{
		WorldInstance* world = GetWorldInstance();
		if (!world)
		{
			return true;
		}

		MapData* mapData = world->GetMapData();
		return !mapData || mapData->IsInLineOfSight(GetPosition(), other.GetPosition());
	}

	void GameUnitS::AddAttackingUnit(const GameUnitS &attacker)
	{
		const bool added = m_attackingUnits.optionalAdd(&attacker);
		SetInCombat(true, attacker.IsPlayer());

		if (added)
		{
			// Assisting pets defend their owner
			if (m_pets)
			{
				m_pets->OnOwnerAttacked(attacker.GetGuid());
			}

			// A pet's fight is its owner's fight
			if (GetOwnerGuid() != 0)
			{
				NotifyPetOwnerOfAttacker(*this, attacker.GetGuid());
			}
		}
	}

	void GameUnitS::RemoveAttackingUnit(const GameUnitS &attacker)
	{
		m_attackingUnits.remove(&attacker);
		if (m_attackingUnits.empty() && !IsAnyPetInCombat())
		{
			SetInCombat(false, attacker.IsPlayer());
		}
	}

	bool GameUnitS::IsAnyPetInCombat() const
	{
		return m_pets && m_pets->IsAnyPetInCombat();
	}

	void GameUnitS::LeaveCombatIfIdle()
	{
		// Still attacked, in a pvp fight, or fighting through a pet
		if (!IsInCombat() || !m_attackingUnits.empty() || m_pvpCombatCountdown.IsRunning() || IsAnyPetInCombat())
		{
			return;
		}

		SetInCombat(false, false);
	}

	void GameUnitS::RemoveAllAttackingUnits()
	{
		m_attackingUnits.clear();
		SetInCombat(false, false);
	}

	float GameUnitS::GetBaseSpeed(const MovementType type) const
	{
		if (const auto it = m_baseSpeeds.find(static_cast<uint8>(type)); it != m_baseSpeeds.end())
		{
			return it->second;
		}

		return GetDefaultMovementSpeed(type);
	}

	void GameUnitS::SetBaseSpeed(const MovementType type, float speed)
	{
		m_baseSpeeds[type] = speed;
		NotifySpeedChanged(type);
	}

	float GameUnitS::GetSpeed(const MovementType type) const
	{
		const float baseSpeed = GetBaseSpeed(type);
		return baseSpeed * m_speedBonus[type];
	}

	UnitMovementMode GameUnitS::GetMovementMode() const
	{
		return GetUnitMovementModeFromFlags(m_movementInfo.movementFlags);
	}

	void GameUnitS::SetMovementMode(const UnitMovementMode movementMode)
	{
		MovementInfo movementInfo = GetMovementInfo();
		if (GetUnitMovementModeFromFlags(movementInfo.movementFlags) == movementMode)
		{
			return;
		}

		SetUnitMovementModeOnFlags(movementInfo.movementFlags, movementMode);
		movementInfo.timestamp = GetAsyncTimeMs();
		ApplyMovementInfo(movementInfo);
	}

	void GameUnitS::NotifySpeedChanged(MovementType type, bool initial)
	{
		float speed = 1.0f;

		auto changeType = MovementChangeType::Invalid;
		switch (type)
		{
		case movement_type::Backwards:
			changeType = MovementChangeType::SpeedChangeRunBack;
			break;
		case movement_type::Walk:
			changeType = MovementChangeType::SpeedChangeWalk;
			break;
		case movement_type::Run:
			changeType = MovementChangeType::SpeedChangeRun;
			break;
		case movement_type::Swim:
			changeType = MovementChangeType::SpeedChangeSwim;
			break;
		case movement_type::SwimBackwards:
			changeType = MovementChangeType::SpeedChangeSwimBack;
			break;
		case movement_type::Turn:
			changeType = MovementChangeType::SpeedChangeTurnRate;
			break;
		case movement_type::Flight:
			changeType = MovementChangeType::SpeedChangeFlightSpeed;
			break;
		case movement_type::FlightBackwards:
			changeType = MovementChangeType::SpeedChangeFlightBackSpeed;
			break;
		default:
			ELOG("Invalid speed change type!");
			UNREACHABLE();
			return;
		}

		// Apply speed buffs
		int32 mainSpeedMod = 0;
		float stackBonus = 1.0f, nonStackBonus = 1.0f;

		// Bonuses for running do not count in water, which has its own aura
		const bool isSwimming = type == movement_type::Swim || type == movement_type::SwimBackwards;
		if (isSwimming)
		{
			mainSpeedMod = GetMaximumBasePoints(aura_type::ModSwimSpeed);
		}
		else
		{
			mainSpeedMod = GetMaximumBasePoints(aura_type::ModIncreaseSpeed);
			stackBonus = GetTotalMultiplier(aura_type::ModSpeedAlways);
			nonStackBonus = (100.0f + static_cast<float>(GetMaximumBasePoints(aura_type::ModSpeedNonStacking))) / 100.0f;
		}

		const float bonus = nonStackBonus > stackBonus ? nonStackBonus : stackBonus;
		speed = mainSpeedMod ? bonus * (100.0f + static_cast<float>(mainSpeedMod)) / 100.0f : bonus;

		// Apply slow buffs
		int32 slow = GetMinimumBasePoints(aura_type::ModDecreaseSpeed);
		int32 slowNonStack = GetMinimumBasePoints(aura_type::ModSpeedNonStacking);
		slow = slow < slowNonStack ? slow : slowNonStack;
		if (isSwimming)
		{
			slow = std::min(slow, GetMinimumBasePoints(aura_type::ModSwimSpeed));
		}

		// Slow has to be <= 0
		ASSERT(slow <= 0);
		if (slow)
		{
			speed += (speed * static_cast<float>(slow) / 100.0f);
		}

		float oldBonus = m_speedBonus[type];

		// If there is a pending movement change...
		if (!initial)
		{
			if (!m_pendingMoveChanges.empty())
			{
				// Iterate backwards until we find a pending movement change for this move type
				for (auto it = m_pendingMoveChanges.crbegin(); it != m_pendingMoveChanges.crend(); ++it)
				{
					if (it->changeType == changeType)
					{
						oldBonus = it->speed / GetBaseSpeed(type);
						break;
					}
				}
			}
		}

		// if (oldBonus != speed)
		{
			// If there is a watcher, we need to notify him about this change first, and he needs
			// to send an ack packet before we finally apply the speed change. If there is no
			// watcher, we simply apply the speed change as this is most likely a creature which isn't
			// controlled by a player (however, mind-controlled creatures will have a m_netWatcher).
			// While restoring persisted auras at login the ack path must be skipped as well: the
			// client hasn't received its spawn packet yet and can never ack, which would trip the
			// ack-timeout anti-cheat kick. The restored speed is part of the spawn packet instead.
			if (m_netUnitWatcher != nullptr && !initial && !m_restoringAuras)
			{
				const uint32 ackId = GenerateAckId();
				const float absSpeed = GetBaseSpeed(type) * speed;

				// Expect ack opcode
				PendingMovementChange change;
				change.counter = ackId;
				change.changeType = changeType;
				change.speed = absSpeed;
				change.timestamp = GetAsyncTimeMs();
				PushPendingMovementChange(change);

				// Notify the watcher
				m_netUnitWatcher->OnSpeedChangeApplied(type, absSpeed, ackId);
			}
			else
			{
				// Immediately apply speed change
				ApplySpeedChange(type, speed);
			}
		}
	}

	void GameUnitS::ApplySpeedChange(MovementType type, float speed, bool initial)
	{
		// Now store the speed bonus value
		m_speedBonus[type] = speed;

		// Notify all tile subscribers about this event
		if (!initial)
		{
			// Send packets to all listeners around except ourself
			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			game::Protocol::OutgoingPacket packet(sink);

			static const uint16 moveOpCodes[MovementType::Count] = {
				game::realm_client_packet::MoveSetWalkSpeed,
				game::realm_client_packet::MoveSetRunSpeed,
				game::realm_client_packet::MoveSetRunBackSpeed,
				game::realm_client_packet::MoveSetSwimSpeed,
				game::realm_client_packet::MoveSetSwimBackSpeed,
				game::realm_client_packet::MoveSetTurnRate,
				game::realm_client_packet::SetFlightSpeed,
				game::realm_client_packet::SetFlightBackSpeed};

			packet.Start(moveOpCodes[type]);
			packet
				<< io::write_packed_guid(GetGuid())
				<< GetMovementInfo()
				<< io::write<float>(speed * GetBaseSpeed(type));
			packet.Finish();

			ForEachSubscriberInSight(
				[&packet, &buffer, this](TileSubscriber &subscriber)
				{
					if (&subscriber.GetGameUnit() != this)
					{
						subscriber.SendPacket(packet, buffer);
					}
				});
		}

		// Notify the unit mover about this change
		m_mover->OnMoveSpeedChanged(type);
	}

	uint32 GameUnitS::CalculateArmorReducedDamage(const uint32 attackerLevel, const uint32 damage) const
	{
		const auto& settings = GetCombatSettings();

		float armor = static_cast<float>(Get<uint32>(object_fields::Armor));

		// Apply armor penetration effects
		float armorPenetrationPct = 0.0f;
		// TODO: Get armor penetration from attacker's auras/talents

		if (armorPenetrationPct > 0.0f)
		{
			armor *= (1.0f - std::min(armorPenetrationPct, 100.0f) / 100.0f);
		}

		if (armor < 0.0f)
		{
			armor = 0.0f;
		}

		// Damage reduction = armor / (armor + armor_constant + armor_level_factor * attacker_level)
		// Maximum damage reduction from armor is max_armor_reduction_pct
		float armorFactor = armor / (armor + settings.armor_constant() + settings.armor_level_factor() * attackerLevel);
		armorFactor = Clamp(armorFactor, 0.0f, settings.max_armor_reduction_pct());

		// Apply the damage reduction
		uint32 reducedDamage = damage - static_cast<uint32>(damage * armorFactor);
		return reducedDamage;
	}

	uint64 GameUnitS::GetOwnerGuid() const
	{
		return Get<uint64>(object_fields::Owner);
	}

	void GameUnitS::SetOwnerGuid(const uint64 ownerGuid)
	{
		Set<uint64>(object_fields::Owner, ownerGuid);
	}

	const GameUnitS& GameUnitS::GetTopOwner() const
	{
		const GameUnitS* current = this;
		for (uint32 depth = 0; depth < MaxOwnerChainDepth; ++depth)
		{
			const uint64 ownerGuid = current->GetOwnerGuid();
			if (ownerGuid == 0)
			{
				break;
			}

			WorldInstance* world = const_cast<GameUnitS*>(current)->GetWorldInstance();
			if (!world)
			{
				break;
			}

			const GameUnitS* owner = world->FindByGuid<GameUnitS>(ownerGuid);
			if (!owner)
			{
				break;
			}

			current = owner;
		}

		return *current;
	}

	bool GameUnitS::SharesTopOwnerWith(const GameUnitS& other) const
	{
		return &GetTopOwner() == &other.GetTopOwner();
	}

	PetManager& GameUnitS::GetPets()
	{
		if (!m_pets)
		{
			m_pets = std::make_unique<PetManager>(*this);
		}

		return *m_pets;
	}

	bool GameUnitS::UnitIsEnemy(const GameUnitS &other) const
	{
		const GameUnitS& topOwner = GetTopOwner();
		const GameUnitS& otherTopOwner = other.GetTopOwner();
		if (&topOwner == &otherTopOwner)
		{
			return false;
		}

		return FactionIsEnemy(topOwner, otherTopOwner);
	}

	bool GameUnitS::UnitIsFriendly(const GameUnitS &other) const
	{
		const GameUnitS& topOwner = GetTopOwner();
		const GameUnitS& otherTopOwner = other.GetTopOwner();
		if (&topOwner == &otherTopOwner)
		{
			return true;
		}

		return FactionIsFriendly(topOwner, otherTopOwner);
	}

	bool GameUnitS::UnitCanAttack(const GameUnitS &other) const
	{
		return other.GetGuid() != GetGuid() && !UnitIsFriendly(other);
	}

	bool GameUnitS::FactionIsEnemy(const GameUnitS &unit, const GameUnitS &other)
	{
		const proto::FactionTemplateEntry *faction = unit.GetFactionTemplate();
		const proto::FactionTemplateEntry *otherFaction = other.GetFactionTemplate();

		if (!faction || !otherFaction)
		{
			return false;
		}

		if (faction == otherFaction ||
			faction->faction() == otherFaction->faction())
		{
			return false;
		}

		for (int i = 0; i < faction->enemies_size(); ++i)
		{
			const auto &enemy = faction->enemies(i);
			if (enemy == otherFaction->faction())
			{
				return true;
			}
		}

		for (int i = 0; i < faction->friends_size(); ++i)
		{
			const auto &friendly = faction->friends(i);
			if (friendly == otherFaction->faction())
			{
				return false;
			}
		}

		if (faction->enemymask() != 0 && (faction->enemymask() & otherFaction->selfmask()) != 0)
		{
			return true;
		}

		return false;
	}

	bool GameUnitS::FactionIsFriendly(const GameUnitS &unit, const GameUnitS &other)
	{
		const proto::FactionTemplateEntry *faction = unit.GetFactionTemplate();
		const proto::FactionTemplateEntry *otherFaction = other.GetFactionTemplate();

		if (!faction || !otherFaction)
		{
			return false;
		}

		if (faction == otherFaction ||
			faction->faction() == otherFaction->faction())
		{
			return true;
		}

		for (int i = 0; i < faction->enemies_size(); ++i)
		{
			const auto &enemy = faction->enemies(i);
			if (enemy == otherFaction->faction())
			{
				return false;
			}
		}

		for (int i = 0; i < faction->friends_size(); ++i)
		{
			const auto &friendly = faction->friends(i);
			if (friendly == otherFaction->faction())
			{
				return true;
			}
		}

		return (faction->friendmask() & otherFaction->selfmask()) != 0;
	}

	const proto::FactionTemplateEntry *GameUnitS::GetFactionTemplate() const
	{
		// Do we have a cache?
		if (m_cachedFactionTemplate)
		{
			// Check if cache is still valid
			if (Get<uint32>(object_fields::FactionTemplate) == m_cachedFactionTemplate->id())
			{
				// All good, return cache
				return m_cachedFactionTemplate;
			}
		}

		// Refresh or build cache
		m_cachedFactionTemplate = m_project.factionTemplates.getById(Get<uint32>(object_fields::FactionTemplate));
		return m_cachedFactionTemplate;
	}

	void GameUnitS::SetBinding(uint32 mapId, const Vector3 &position, const Radian &facing)
	{
		m_bindMap = mapId;
		m_bindPosition = position;
		m_bindFacing = facing;
	}

	void GameUnitS::OnKilled(GameUnitS *killer)
	{
		TriggerProcEvent(spell_proc_flags::Death, this, 0, 0, 0, false, 0);
		TriggerProcEvent(spell_proc_flags::Killed, killer, 0, 0, 0, false, 0);

		m_spellCast->StopCast(spell_interrupt_flags::Any);

		StopAttack();
		SetTarget(0);
		StopRegeneration();

		Set<uint64>(object_fields::TargetUnit, 0);

		// Dying ends combat without going through SetInCombat, so tell subclasses here: anything
		// that mirrors the combat state (player Vigor) would otherwise stay "in combat" for good.
		if (IsInCombat())
		{
			OnCombatStateChanging(false);
		}
		RemoveFlag<uint32>(object_fields::Flags, unit_flags::InCombat);

		// Temporary pets die with their owner's life.
		if (m_pets)
		{
			m_pets->DespawnTemporaryPets();
		}

		killed(killer);

		// Remove all auras on death, but keep passive auras (e.g. talents) active.
		// Passive auras represent permanent modifiers like talent-based spell mods which
		// must persist through death - otherwise the client (which mirrors spell mods via
		// OnSpellModChanged) would lose them and tooltips would revert to base values, while
		// the server would only restore them on the next passive spell activation (respawn).
		std::vector<std::shared_ptr<AuraContainer>> aurasToRemove;
		for (auto &aura : m_auras)
		{
			if (aura->GetSpell().attributes(0) & spell_attributes::Passive)
			{
				continue;
			}

			aurasToRemove.push_back(aura);
		}

		for (auto &aura : aurasToRemove)
		{
			aura->SetApplied(false);
			RemoveAura(aura);
		}

		RaiseTrigger(trigger_event::OnKilled, killer);

		if (killer && killer != this)
		{
			killer->RaiseTrigger(trigger_event::OnKill, this);
		}
	}

	void GameUnitS::OnSpellCastEnded(bool succeeded)
	{
		finishedCasting(succeeded);

		// A configured auto-attack spell is instant, so this runs nested inside the swing that
		// cast it. That swing owns its own bookkeeping: it stamped its hand on entry and arms the
		// next swing on the way out. Doing any of it here as well arms the countdown a second
		// time for a single swing, leaving a superseded timer event behind on every swing.
		//
		// It is also what keeps the countdown check below honest: Countdown clears m_running before
		// raising `ended`, so from inside a swing the swing countdown reports itself stopped and
		// would be mistaken for a cast that had paused it.
		if (m_resolvingAutoAttackSwing)
		{
			return;
		}

		// A cast that occupied the attacker resets the swing timer: the next swing lands a full
		// interval after the cast ends rather than resuming part-way through the interval it was
		// in. A still-running countdown means this cast did no such thing -- CastSpell stops the
		// countdown only for a cast with a cast time -- so there is nothing to resume and nothing
		// to reset. An instant ability must not push the swing back: a rotation firing instants
		// faster than the swing interval would otherwise never land an auto-attack at all.
		if (m_attackSwingCountdown.IsRunning())
		{
			return;
		}

		if (m_victim.lock())
		{
			m_lastMainHand = GetAsyncTimeMs();

			// The off-hand is reset by dropping its countdown rather than by stamping m_lastOffHand.
			// RefreshOffhandSwingTimer -- which TriggerNextAutoAttack calls -- leaves a running
			// off-hand timer at its current phase and re-seeds a stopped one half a swing out of
			// phase with the main hand. Cancelling here is what makes the reset reach the off-hand,
			// and going through the re-seed keeps the two hands off the same tick, which stamping
			// both to the same instant would undo.
			m_offhandSwingCountdown.Cancel();
			m_lastOffHand = 0;

			TriggerNextAutoAttack();
		}
	}

	void GameUnitS::StopSwingForCast()
	{
		// Cancel() already no-ops on a stopped countdown, including from inside its own `ended`.
		m_attackSwingCountdown.Cancel();
	}

	void GameUnitS::OnRegeneration()
	{
		// The sync: the only settle that queues an object update by itself. Values settled silently
		// since the last update go out with it. The rates may have changed since (five second rule
		// window end).
		SettleRegeneration(GetAsyncTimeMs(), true);
		UpdateRegenRateFields();

		if (HasUnsentRegeneration())
		{
			if (WorldInstance* worldInstance = GetWorldInstance())
			{
				worldInstance->AddObjectUpdate(*this);
			}
		}
	}

	bool GameUnitS::HasUnsentRegeneration() const
	{
		if (!m_fields.IsFieldMarkedAsChanged(object_fields::Health))
		{
			for (uint8 type = power_type::Mana; type <= power_type::Energy; ++type)
			{
				if (m_fields.IsFieldMarkedAsChanged(object_fields::Mana + type))
				{
					return true;
				}
			}

			return false;
		}

		return true;
	}

	namespace
	{
		/// Regeneration rates in class data are amounts per regeneration tick of two seconds.
		constexpr float RegenTickSeconds = 2.0f;

		/// Adds regenerated points to a value, carrying the fraction of a point in remainder.
		/// @returns The new value.
		int64 ApplyRegeneration(const int64 value, const int64 maxValue, const float gained, float& remainder)
		{
			const float total = remainder + gained;
			const float whole = std::trunc(total);
			remainder = total - whole;

			int64 result = value + static_cast<int64>(whole);
			if (result >= maxValue)
			{
				result = maxValue;
				remainder = 0.0f;
			}
			else if (result <= 0)
			{
				result = 0;
				remainder = 0.0f;
			}

			return result;
		}
	}

	float GameUnitS::GetHealthRegenPerSecond() const
	{
		if (!IsAlive() || !RegeneratesHealth())
		{
			return 0.0f;
		}

		float rate = GetEffectiveHealthRegenPerTick() / RegenTickSeconds;
		if (IsInCombat())
		{
			rate *= GetCombatSettings().in_combat_health_regen_percent() / 100.0f;
		}

		return std::max(rate, 0.0f);
	}

	float GameUnitS::GetPowerRegenPerSecond(const PowerType powerType, const bool casting) const
	{
		if (!IsAlive() || !RegeneratesPower())
		{
			return 0.0f;
		}

		ASSERT(static_cast<uint8>(powerType) < static_cast<uint8>(power_type::Count_));
		const float auraScale = 1.0f + m_powerRegenPctBonus[static_cast<uint8>(powerType)] / 100.0f;

		switch (powerType)
		{
		case power_type::Mana:
			return std::max((casting ? GetCastingManaRegenPerTick() : m_manaRegenPerTick) * auraScale / RegenTickSeconds, 0.0f);
		case power_type::Energy:
			return std::max(GetCombatSettings().energy_regen_per_second() * auraScale
				* (1.0f + GetEnergyRegenBonusPct() / 100.0f), 0.0f);
		case power_type::Rage:
			// Rage decays out of combat; regeneration bonuses must not speed up the decay
			return IsInCombat() ? 0.0f : -GetCombatSettings().rage_decay_per_second();
		default:
			return 0.0f;
		}
	}

	void GameUnitS::SettleRegeneration()
	{
		SettleRegeneration(GetAsyncTimeMs());
	}

	void GameUnitS::PauseHealthRegeneration(const GameTime until)
	{
		if (until <= m_healthRegenPausedUntil)
		{
			return;
		}

		// Everything regenerated so far was earned before the pause
		SettleRegeneration();
		m_healthRegenPausedUntil = until;
		UpdateRegenRateFields();
		ScheduleRegenSync();
	}

	void GameUnitS::SettleRegeneration(const GameTime now)
	{
		SettleRegeneration(now, false);
	}

	void GameUnitS::SettleRegeneration(const GameTime now, const bool replicate)
	{
		if (now <= m_regenSettledAt)
		{
			return;
		}

		const GameTime from = m_regenSettledAt;
		m_regenSettledAt = now;

		if (!m_regenActive || !IsAlive())
		{
			m_regenRemainder.fill(0.0f);
			return;
		}

		const float seconds = static_cast<float>(now - from) / 1000.0f;

		if (const float rate = GetHealthRegenPerSecond(); rate != 0.0f)
		{
			// A pause may end anywhere inside the settled interval
			const GameTime regeneratesFrom = std::max(from, m_healthRegenPausedUntil);
			if (regeneratesFrom < now)
			{
				const float regenSeconds = static_cast<float>(now - regeneratesFrom) / 1000.0f;
				const int64 health = ApplyRegeneration(GetHealth(), GetMaxHealth(), rate * regenSeconds, m_regenRemainder[0]);
				Set<uint32>(object_fields::Health, static_cast<uint32>(health), replicate);
			}
		}

		for (uint8 type = power_type::Mana; type <= power_type::Energy; ++type)
		{
			const auto powerType = static_cast<PowerType>(type);

			float gained = GetPowerRegenPerSecond(powerType) * seconds;
			if (powerType == power_type::Mana)
			{
				// Within the five second rule window only the casting rate flows. The window may end
				// anywhere inside the settled interval.
				const GameTime windowEnd = m_lastManaUse + GetCombatSettings().five_second_rule_ms();
				if (m_lastManaUse != 0 && windowEnd > from)
				{
					const float castingSeconds = static_cast<float>(std::min(windowEnd, now) - from) / 1000.0f;
					gained = GetPowerRegenPerSecond(powerType, true) * castingSeconds
						+ GetPowerRegenPerSecond(powerType, false) * (seconds - castingSeconds);
				}
			}

			if (gained == 0.0f && m_regenRemainder[1 + type] == 0.0f)
			{
				continue;
			}

			const int64 power = ApplyRegeneration(Get<int32>(object_fields::Mana + type), Get<uint32>(object_fields::MaxMana + type),
				gained, m_regenRemainder[1 + type]);
			Set<int32>(object_fields::Mana + type, static_cast<int32>(power), replicate);
		}

		ScheduleRegenSync();
	}

	bool GameUnitS::IsRegenerationMoving() const
	{
		if (!m_regenActive)
		{
			return false;
		}

		if (GetHealthRegenPerSecond() > 0.0f && GetHealth() < GetMaxHealth())
		{
			return true;
		}

		for (uint8 type = power_type::Mana; type <= power_type::Energy; ++type)
		{
			const auto powerType = static_cast<PowerType>(type);
			const int32 power = Get<int32>(object_fields::Mana + type);
			const int32 maxPower = Get<int32>(object_fields::MaxMana + type);

			// Mana may only be paused by the five second rule: its normal rate resumes later
			const float rate = powerType == power_type::Mana
				? std::max(GetPowerRegenPerSecond(powerType, true), GetPowerRegenPerSecond(powerType, false))
				: GetPowerRegenPerSecond(powerType);
			if ((rate > 0.0f && power < maxPower) || (rate < 0.0f && power > 0))
			{
				return true;
			}
		}

		return false;
	}

	void GameUnitS::ScheduleRegenSync() const
	{
		if (m_regenCountdown.IsRunning() || (!IsRegenerationMoving() && !HasUnsentRegeneration()))
		{
			return;
		}

		const GameTime now = GetAsyncTimeMs();
		GameTime end = now + GetCombatSettings().regen_sync_interval_ms();

		// The mana rate changes when the five second rule window ends: sync then
		if (IsInFiveSecondRule(now))
		{
			end = std::min(end, m_lastManaUse + GetCombatSettings().five_second_rule_ms());
		}

		// The same goes for the health rate at the end of a pause
		if (now < m_healthRegenPausedUntil)
		{
			end = std::min(end, m_healthRegenPausedUntil);
		}

		m_regenCountdown.SetEnd(end);
	}

	void GameUnitS::AddPower(PowerType powerType, int32 amount)
	{
		SettleRegeneration();

		// Get power and max power
		int32 power = Get<int32>(object_fields::Mana + static_cast<uint8>(powerType));
		const int32 maxPower = Get<uint32>(object_fields::MaxMana + static_cast<uint8>(powerType));

		power += amount;

		if (power < 0)
			power = 0;
		if (power > maxPower)
			power = maxPower;

		Set<int32>(object_fields::Mana + static_cast<uint8>(powerType), power);
	}

	void GameUnitS::GainAutoAttackRage(const WeaponAttack attackType, const float damageBeforeArmor, const float averageDamage)
	{
		if (Get<uint32>(object_fields::PowerType) != power_type::Rage)
		{
			return;
		}

		const float weaponSpeedSeconds = static_cast<float>(GetBaseAutoAttackTime(attackType)) / 1000.0f;
		const float rage = CalculateAutoAttackRage(GetCombatSettings().rage_per_weapon_second(), weaponSpeedSeconds,
			damageBeforeArmor, averageDamage, attackType == weapon_attack::OffhandAttack)
			* GetRageGenerationMultiplier() + m_autoAttackRageRemainder;

		const float wholeRage = std::floor(rage);
		m_autoAttackRageRemainder = rage - wholeRage;
		if (wholeRage > 0.0f)
		{
			AddPower(power_type::Rage, static_cast<int32>(wholeRage));
		}
	}

	void GameUnitS::OnAttackSwingEvent(const AttackSwingEvent attackSwingEvent)
	{
		// Only transitions are reported: a swing that keeps failing for the same reason retries
		// every attack_swing_error_delay_ms, and the client repeats the message on its own.
		if (m_lastAttackSwingEvent == attackSwingEvent)
		{
			return;
		}

		m_lastAttackSwingEvent = attackSwingEvent;

		// The reset value only exists to make the next real outcome count as a transition.
		if (attackSwingEvent == attack_swing_event::Unknown)
		{
			return;
		}

		if (!m_netUnitWatcher)
		{
			return;
		}

		m_netUnitWatcher->OnAttackSwingEvent(attackSwingEvent);
	}

	int32 GameUnitS::GetMaximumBasePoints(const AuraType type) const
	{
		int32 threshold = 0;

		for (auto &aura : m_auras)
		{
			if (!aura)
				continue;

			if (!aura->IsApplied())
			{
				continue;
			}

			const int32 max = aura->GetMaximumBasePoints(type);
			if (max > threshold)
			{
				threshold = max;
			}
		}

		return threshold;
	}

	int32 GameUnitS::GetMinimumBasePoints(const AuraType type) const
	{
		int32 threshold = 0;

		for (auto &aura : m_auras)
		{
			if (!aura)
				continue;

			if (!aura->IsApplied())
			{
				continue;
			}

			const int32 min = aura->GetMinimumBasePoints(type);
			if (min < threshold)
			{
				threshold = min;
			}
		}

		return threshold;
	}

	float GameUnitS::GetTotalMultiplier(const AuraType type) const
	{
		float multiplier = 1.0f;

		for (auto &aura : m_auras)
		{
			if (!aura)
				continue;

			if (!aura->IsApplied())
			{
				continue;
			}

			multiplier *= aura->GetTotalMultiplier(type);
		}

		return multiplier;
	}

	float GameUnitS::GetIncomingDamageTakenMultiplier(const GameUnitS* attacker, const SpellDmgClass dmgClass) const
	{
		float multiplier = 1.0f;

		for (const auto& aura : m_auras)
		{
			if (!aura || !aura->IsApplied())
			{
				continue;
			}

			const proto::SpellEntry& auraSpell = aura->GetSpell();
			if (auraSpell.dmgclass() != spell_dmg_class::None && auraSpell.dmgclass() != dmgClass)
			{
				continue;
			}

			if (aura->IsHostileTargetAura())
			{
				if (!attacker || aura->GetCasterId() != attacker->GetGuid())
				{
					continue;
				}
			}

			for (const auto& effect : aura->GetAuraEffects())
			{
				if (!effect || effect->GetType() != aura_type::ModDamageTakenPct)
				{
					continue;
				}

				multiplier = ApplyPctModifier(multiplier, effect->GetBasePoints());
			}
		}

		return std::max(multiplier, 0.0f);
	}

	float GameUnitS::GetPowerThresholdDamageMultiplier() const
	{
		// Bonuses from several auras add up (two +10% auras are +20%, not +21%).
		float bonusPct = 0.0f;

		for (const auto& aura : m_auras)
		{
			if (!aura || !aura->IsApplied())
			{
				continue;
			}

			for (const auto& effect : aura->GetAuraEffects())
			{
				if (!effect || effect->GetType() != aura_type::ModDamageDonePctAbovePower)
				{
					continue;
				}

				const int32 powerType = effect->GetEffect().miscvaluea();
				if (powerType < 0 || powerType >= static_cast<int32>(power_type::Count_) || powerType == power_type::Health)
				{
					continue;
				}

				if (Get<int32>(object_fields::Mana + powerType) >= effect->GetEffect().miscvalueb())
				{
					bonusPct += static_cast<float>(effect->GetBasePoints());
				}
			}
		}

		return std::max(1.0f + bonusPct / 100.0f, 0.0f);
	}

	void GameUnitS::OnDespawnTimer()
	{
		if (m_worldInstance)
		{
			m_worldInstance->RemoveGameObject(*this);
		}
	}

	void GameUnitS::GetAutoAttackDamageRange(WeaponAttack /*attackType*/, float& outMin, float& outMax) const
	{
		// Base units only have a single weapon damage range (main hand). Players override this
		// to source the off-hand weapon's damage when resolving an off-hand swing.
		outMin = Get<float>(object_fields::MinDamage);
		outMax = Get<float>(object_fields::MaxDamage);
	}

	uint32 GameUnitS::GetBaseAutoAttackTime(WeaponAttack /*attackType*/) const
	{
		// Base units swing both hands on the same speed. Players override this to use the
		// off-hand weapon's own delay.
		return m_baseAttackTime;
	}

	uint32 GameUnitS::GetAutoAttackTime(const WeaponAttack attackType) const
	{
		// Shortest swing time attack speed auras can reach, so a stack of haste never makes a unit
		// swing on every tick (a base time below it is left alone).
		constexpr uint32 minAttackTime = 100;

		const uint32 baseTime = GetBaseAutoAttackTime(attackType);
		const uint32 scaled = static_cast<uint32>(std::lround(static_cast<double>(baseTime) / static_cast<double>(GetAttackSpeedMultiplier())));
		return std::max(scaled, std::min(baseTime, minAttackTime));
	}

	void GameUnitS::SetBaseAttackTime(const uint32 attackTime)
	{
		m_baseAttackTime = attackTime;
		Set<uint32>(object_fields::BaseAttackTime, GetAutoAttackTime(weapon_attack::BaseAttack));
	}

	void GameUnitS::ModifyAttackSpeedPctBonus(const float amount, const bool apply)
	{
		m_attackSpeedPctBonus += apply ? amount : -amount;

		// Only the fields the client displays change: the swing already scheduled keeps its time,
		// and TriggerNextAutoAttack picks the new interval up for the next one.
		Set<float>(object_fields::AttackSpeedMultiplier, GetAttackSpeedMultiplier());
		Set<uint32>(object_fields::BaseAttackTime, GetAutoAttackTime(weapon_attack::BaseAttack));
	}

	bool GameUnitS::ShouldDualWield() const
	{
		return CanDualWield() && HasUsableOffhandWeapon();
	}

	void GameUnitS::RefreshOffhandSwingTimer()
	{
		if (!ShouldDualWield())
		{
			m_offhandSwingCountdown.Cancel();
			return;
		}

		// Already running - leave its current phase untouched.
		if (m_offhandSwingCountdown.IsRunning())
		{
			return;
		}

		// Seed the off-hand phase so the first swing lands roughly half an off-hand swing-time
		// from now. This keeps the two hands out of phase even when both weapons share the exact
		// same attack speed, so they never swing on the same tick.
		const GameTime now = GetAsyncTimeMs();
		const uint32 offhandTime = GetAutoAttackTime(weapon_attack::OffhandAttack);

		// A swing that has just happened still counts. Otherwise stopping and starting the attack
		// again would bring the next one forward each time.
		m_lastOffHand = std::max<GameTime>(m_lastOffHand, now - offhandTime + (offhandTime / 2));
		TriggerNextOffhandAttack();
	}

	void GameUnitS::TriggerNextAutoAttack()
	{
		const GameTime now = GetAsyncTimeMs();
		GameTime nextAttackSwing = now;

		const GameTime mainHandCooldown = m_lastMainHand + GetAutoAttackTime(weapon_attack::BaseAttack);
		if (mainHandCooldown > nextAttackSwing)
		{
			nextAttackSwing = mainHandCooldown;
		}

		m_attackSwingCountdown.SetEnd(nextAttackSwing);

		// Keep the off-hand swing timer in sync with the current dual-wield state (handles
		// weapons being equipped/unequipped mid-combat).
		RefreshOffhandSwingTimer();
	}

	void GameUnitS::TriggerNextOffhandAttack()
	{
		const GameTime now = GetAsyncTimeMs();
		GameTime nextAttackSwing = now;

		const GameTime offHandCooldown = m_lastOffHand + GetAutoAttackTime(weapon_attack::OffhandAttack);
		if (offHandCooldown > nextAttackSwing)
		{
			nextAttackSwing = offHandCooldown;
		}

		m_offhandSwingCountdown.SetEnd(nextAttackSwing);
	}

	void GameUnitS::OnAttackSwing()
	{
		ExecuteAutoAttackSwing(weapon_attack::BaseAttack);
	}

	void GameUnitS::OnOffhandAttackSwing()
	{
		// Guard against stale timers: if dual wield was lost (weapon unequipped or broken, capability
		// removed) since the timer was scheduled, just stop swinging the off-hand.
		if (!ShouldDualWield())
		{
			m_offhandSwingCountdown.Cancel();
			return;
		}

		ExecuteAutoAttackSwing(weapon_attack::OffhandAttack);
	}

	void GameUnitS::ExecuteAutoAttackSwing(const WeaponAttack attackType)
	{
		const bool isOffhand = (attackType == weapon_attack::OffhandAttack);

		// Resolve which swing timer and last-swing timestamp this hand uses.
		Countdown& swingCountdown = isOffhand ? m_offhandSwingCountdown : m_attackSwingCountdown;
		GameTime& lastSwing = isOffhand ? m_lastOffHand : m_lastMainHand;

		// Remember which hand we're resolving so spell effects can source the correct weapon.
		m_currentAutoAttackType = attackType;

		const auto& settings = GetCombatSettings();

		// Error delay from combat settings
		const GameTime attackSwingErrorDelay = settings.attack_swing_error_delay_ms();

		// Remember that we tried to swing just now
		const GameTime now = GetAsyncTimeMs();
		lastSwing = now;

		if (!IsAlive())
		{
			// Stop rather than just dropping the victim, for the same reason as the dead-victim
			// branch below: both halves of the attack state go together. A unit that dies has
			// already been stopped by OnKilled, so this is the defensive path -- but it is the
			// last one that could clear one half and leave the other.
			StopAttack();
			return;
		}

		auto victim = m_victim.lock();
		if (!victim)
		{
			return;
		}

		// Stop attacking if target can no longer be seen
		if (!victim->CanBeSeenBy(*this))
		{
			StopAttack();
			return;
		}

		// Turn to target if not an attacking player
		if (GetTypeId() != ObjectTypeId::Player)
		{
			// We don't need to send this to the client as the client will display this itself
			m_movementInfo.timestamp = GetAsyncTimeMs();
			m_movementInfo.facing = GetAngle(*victim);
		}

		// Victim must be alive in order to attack
		if (!victim->IsAlive())
		{
			// The main-hand swing drives the client-facing swing-error UI; the off-hand stays silent
			// to avoid duplicate error messages, and the stop rides along inside the same guard so the
			// client always gets the reason before the acknowledgement. (An off-hand swing that gets
			// here first therefore leaves the state alone; the next main-hand swing settles it.)
			if (!isOffhand)
			{
				OnAttackSwingEvent(AttackSwingEvent::TargetDead);

				// Both halves of the attack state are cleared together: the victim, and the replicated
				// unit_flags::Attacking that the client reads as IsWeaponDrawn(). Dropping the victim
				// alone stranded that flag with nothing behind it and sent no AttackStop, which is the
				// client's only acknowledgement -- and nothing cleared it afterwards, because
				// SetVictim(nullptr) disconnects the very signals VictimDespawned would arrive on.
				// A player could paper over it by toggling attack off; a creature has no client to do
				// that for it.
				StopAttack();
			}
			return;
		}

		// Get the distance - use combined melee reach of both attacker and target.
		// When both units are moving simultaneously (equal-speed chase), widen the
		// effective range by a small bonus so auto-attacks connect reliably instead
		// of the attacker perpetually trailing just outside range.
		const float attackRange = GetMeleeAttackReach() + victim->GetMeleeReach();
		const bool bothMoving = IsMoving() && victim->IsMoving();
		const float effectiveRange = attackRange + (bothMoving ? MELEE_CHASE_RANGE_BONUS : 0.0f);
		if (victim->GetSquaredDistanceTo(GetPosition(), false) > (effectiveRange * effectiveRange) ||
			UnreachableTargetTracker::IsOutOfMeleeHeight(GetPosition(), GetMovementInfo().IsFalling(), victim->GetPosition(), victim->GetMovementInfo().IsFalling(), effectiveRange))
		{
			if (!isOffhand)
			{
				OnAttackSwingEvent(AttackSwingEvent::OutOfRange);
			}
			swingCountdown.SetEnd(GetAsyncTimeMs() + attackSwingErrorDelay);
			return;
		}

		// Target must be in front of us
		if (!IsFacingTowards(*victim))
		{
			if (!isOffhand)
			{
				OnAttackSwingEvent(AttackSwingEvent::WrongFacing);
			}
			swingCountdown.SetEnd(GetAsyncTimeMs() + attackSwingErrorDelay);
			return;
		}

		// Target must be in line of sight. Auto-attack spells are cast as procs, which skip the
		// spell LoS check, and melee reach easily spans a closed door: without this a swing landed
		// through the door and pulled the creatures behind it into a fight neither side could reach.
		if (!IsInLineOfSightOf(*victim))
		{
			if (!isOffhand)
			{
				OnAttackSwingEvent(AttackSwingEvent::NotInLineOfSight);
			}
			swingCountdown.SetEnd(GetAsyncTimeMs() + attackSwingErrorDelay);
			return;
		}

		// The swing has passed all pre-conditions (alive, in range, facing, LoS) and is going to
		// connect. Remove any auras that are interrupted by attacking (e.g. "removed when attacking").
		RemoveAurasByInterrupt(spell_aura_interrupt_flags::Attack);

		// Tell the client the swing landed, clearing any error it is still repeating. Reported
		// here rather than after the hit resolves: a killing blow runs StopAttack, which forgets
		// the swing state, and reporting afterwards would then look like a fresh transition and
		// put one stray packet on the wire per kill. Only the main hand drives the swing-error UI.
		if (!isOffhand)
		{
			OnAttackSwingEvent(AttackSwingEvent::Success);
		}

		// Check if we have a configured auto-attack spell to use instead of the legacy hardcoded combat
		const proto::SpellEntry* autoAttackSpell = GetAutoAttackSpell(attackType);
		if (autoAttackSpell)
		{
			// Cast the auto-attack spell targeting the victim.
			// The spell itself handles damage calculation, combat table, procs, etc.
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(victim->GetGuid());

			// Auto-attack spells are always instant and treated as procs (no resource cost, no cooldown check).
			// The cast completes synchronously, so OnSpellCastEnded runs before CastSpell returns; the
			// flag tells it to leave this swing's timer bookkeeping alone.
			{
				AssignOnExit<bool> resetResolvingFlag{ m_resolvingAutoAttackSwing, false };
				m_resolvingAutoAttackSwing = true;
				CastSpell(targetMap, *autoAttackSpell, 0, true);
			}

			// The cast can end the fight outright -- a killing blow runs StopAttack, which cancels
			// both swing countdowns and clears the victim. That cancel cannot defend itself here:
			// the countdown clears m_running before raising `ended`, so Countdown::Cancel sees a
			// stopped timer and does nothing. Re-arming regardless would resurrect the swing that
			// was just stopped, so only schedule the next one while we still have a victim.
			if (!m_victim.expired())
			{
				if (isOffhand)
				{
					TriggerNextOffhandAttack();
				}
				else
				{
					TriggerNextAutoAttack();
				}
			}

			RaiseTrigger(trigger_event::OnAttackSwing, victim.get());
			return;
		}

		// === Legacy hardcoded auto-attack logic (fallback when no auto-attack spell is configured) ===

		// Calculate melee hit outcome
		const MeleeAttackOutcome outcome = RollMeleeOutcomeAgainst(*victim, attackType);

		// Calculate damage between minimum and maximum damage for the swinging hand.
		float weaponMinDamage = 0.0f, weaponMaxDamage = 0.0f;
		GetAutoAttackDamageRange(attackType, weaponMinDamage, weaponMaxDamage);
		std::uniform_real_distribution distribution(weaponMinDamage, weaponMaxDamage + 1.0f);
		float rawDamage = distribution(randomGenerator);

		// Off-hand swings deal reduced damage (configurable combat setting).
		const float offhandMultiplier = isOffhand ? settings.offhand_damage_multiplier() : 1.0f;
		rawDamage *= offhandMultiplier;

		// Apply damage mods
		rawDamage = CalculateModifiedValue(unit_mods::Damage, rawDamage);
		rawDamage *= GetPowerThresholdDamageMultiplier();

		// An average normal hit of this hand, through the same multipliers: the reference the
		// swing's rage is measured against.
		const float averageDamage = CalculateModifiedValue(unit_mods::Damage, (weaponMinDamage + weaponMaxDamage) * 0.5f * offhandMultiplier) *
			GetPowerThresholdDamageMultiplier();

		uint32 totalDamage = static_cast<uint32>(rawDamage);

		// LeftSwing flags the swing as an off-hand attack so the client can react accordingly.
		uint32 hitInfo = isOffhand ? hit_info::LeftSwing : HitInfo::NormalSwing;
		uint32 victimState = VictimState::Normal;

		bool hit = true;

		switch (outcome)
		{
		case MeleeAttackOutcome::Crit:
			hitInfo |= hit_info::CriticalHit;
			totalDamage = static_cast<uint32>(totalDamage * GetAutoAttackCritMultiplier());
			break;

		case MeleeAttackOutcome::Crushing:
			hitInfo |= hit_info::Crushing;
			totalDamage = static_cast<uint32>(totalDamage * settings.crushing_damage_multiplier());
			break;

		case MeleeAttackOutcome::Glancing:
			hitInfo |= hit_info::Glancing;
			{
				const int32 skillDiff = victim->GetMaxSkillValueForLevel(victim->GetLevel()) - GetMaxSkillValueForLevel(GetLevel());
				float damageReduction = std::min(settings.glancing_max_reduction(), static_cast<float>(skillDiff) * settings.glancing_reduction_per_skill_diff());
				float glancingMod = 1.0f - (damageReduction / 100.0f);
				totalDamage = static_cast<uint32>(totalDamage * glancingMod);
			}
			break;

		case MeleeAttackOutcome::Miss:
			hitInfo |= hit_info::Miss;
			victimState = victim_state::Normal;
			hit = false;
			totalDamage = 0;
			break;

		case MeleeAttackOutcome::Parry:
			hitInfo |= hit_info::Miss;
			victimState = victim_state::Parry;
			hit = false;
			totalDamage = 0;
			break;

		case MeleeAttackOutcome::Dodge:
			hitInfo |= hit_info::Miss;
			victimState = victim_state::Dodge;
			hit = false;
			totalDamage = 0;
			break;

		case MeleeAttackOutcome::Normal:
			// Normal hit, no special flags needed
			break;
		}

		// If the victim is immune to physical damage, negate the swing entirely but still report it
		// so the client can display an "Immune" floating combat text.
		if (hit && victim->IsImmuneToSchool(spell_school::Normal))
		{
			hitInfo |= hit_info::Immune;
			victimState = victim_state::IsImmune;
			hit = false;
			totalDamage = 0;
		}

		// Check for block (block applies after hit determination, only against physical front attacks).
		// The block value comes from equipped items + per-class attribute scaling and may be critically
		// increased; it reduces the damage by a flat amount instead of fully absorbing it.
		uint32 blockedDamage = 0;
		if (hit)
		{
			const BlockResult block = victim->RollMeleeBlock(*this, spell_school::Normal, totalDamage);
			if (block.blocked)
			{
				blockedDamage = block.blockedAmount;
				totalDamage -= blockedDamage;

				hitInfo |= hit_info::Block;
				victimState = victim_state::Blocks;

				// Notify block event
				victim->OnBlock();
			}
		}

		// Rage is measured before armor, so the target's armor does not change it.
		const uint32 damageBeforeArmor = hit ? totalDamage : 0;

		// Apply armor reduction
		if (hit && totalDamage > 0)
		{
			totalDamage = victim->CalculateArmorReducedDamage(GetLevel(), totalDamage);
		}

		// Apply incoming damage taken modifiers (ModDamageTakenPct auras). This mirrors the
		// weapon damage spell effect so that both auto-attack paths — the configured
		// auto-attack spell above and this legacy fallback — treat such auras identically.
		if (hit && totalDamage > 0)
		{
			totalDamage = static_cast<uint32>(static_cast<float>(totalDamage) *
				victim->GetIncomingDamageTakenMultiplier(this, spell_dmg_class::Melee));
		}

		// Apply damage absorb effects
		uint32 absorbedDamage = 0;
		// TODO: Implement damage absorption from auras
		totalDamage -= absorbedDamage;

		// Damage events
		if (hit && totalDamage > 0)
		{
			if (victim->Damage(totalDamage, spell_school::Normal, this, damage_type::AttackSwing))
			{
				victim->threatened(*this, totalDamage);
			}
		}
		else
		{
			// Even a swing that dealt no damage (miss, dodge, parry, immune, fully blocked)
			// must still engage the target in combat. Generate zero threat so the victim is
			// added to its threat list and enters combat just like a connecting swing would.
			victim->threatened(*this, 0.0f);
		}

		// Trigger defense events
		if (outcome == melee_attack_outcome::Parry)
		{
			victim->OnParry();
		}
		else if (outcome == melee_attack_outcome::Dodge)
		{
			victim->OnDodge();
		}

		// Notify all subscribers
		SendAttackerStateUpdate(victim->GetGuid(), hitInfo, victimState, totalDamage, spell_school::Normal, absorbedDamage, 0, blockedDamage);

		// Generate rage relative to the hand's weapon potential
		if (damageBeforeArmor > 0)
		{
			GainAutoAttackRage(attackType, static_cast<float>(damageBeforeArmor), averageDamage);
		}

		// Reschedule the swing timer for the hand that just swung, unless the blow ended the
		// fight -- see the matching guard in the auto-attack-spell branch above.
		if (!m_victim.expired())
		{
			if (isOffhand)
			{
				TriggerNextOffhandAttack();
			}
			else
			{
				TriggerNextAutoAttack();
			}
		}

		// Trigger proc events. Misses, dodges and parries raise them too, without a hit flag, so
		// "after you dodge" procs can react (see AuraContainer::HandleProc).
		const bool avoided = outcome == MeleeAttackOutcome::Miss || outcome == MeleeAttackOutcome::Dodge || outcome == MeleeAttackOutcome::Parry;
		if (hit || avoided)
		{
			// Attacker procs (done)
			uint32 procEx = 0;
			if (!hit)
			{
				procEx |= outcome == MeleeAttackOutcome::Miss ? proc_ex_flags::MissHit : 0;
			}
			else if (hitInfo & hit_info::CriticalHit)
			{
				procEx |= proc_ex_flags::CriticalHit;
			}
			else
			{
				procEx |= proc_ex_flags::NormalHit;
			}

			// Check for specific victim states
			if (victimState == victim_state::Dodge)
			{
				procEx |= proc_ex_flags::Dodge;
			}
			else if (victimState == victim_state::Parry)
			{
				procEx |= proc_ex_flags::Parry;
			}
			else if (victimState == victim_state::Blocks)
			{
				procEx |= proc_ex_flags::Block;
			}

			// Flag off-hand swings so procs that care about the swinging hand can react.
			const SpellProcFlags attackerProcFlags = isOffhand
				? static_cast<SpellProcFlags>(spell_proc_flags::DoneMeleeAutoAttack | spell_proc_flags::DoneOffhandAttack)
				: spell_proc_flags::DoneMeleeAutoAttack;

			// Trigger attacker procs
			TriggerProcEvent(attackerProcFlags, victim.get(), totalDamage, procEx, spell_school::Normal, false);

			// Trigger victim procs
			victim->TriggerProcEvent(spell_proc_flags::TakenMeleeAutoAttack, this, totalDamage, procEx, spell_school::Normal, false);
		}

		RaiseTrigger(trigger_event::OnAttackSwing, victim.get());
	}

	void GameUnitS::OnPvpCombatTimer()
	{
		// Leave combat when no other attacking units (and no pet fighting)
		if (m_attackingUnits.empty() && !IsAnyPetInCombat())
		{
			SetInCombat(false, true);
		}
	}

	void GameUnitS::SetVisibility(UnitVisibility x)
	{
		if (m_visibility == x)
		{
			return; // No change
		}

		const bool wasStealth = (m_visibility == unit_visibility::GroupStealth);
		m_visibility = x;

		if (m_worldInstance)
		{
			// Keep the world instance's stealth registry up to date so stealthed units get
			// their per-observer visibility re-evaluated periodically.
			const bool isStealth = (m_visibility == unit_visibility::GroupStealth);
			if (wasStealth != isStealth)
			{
				m_worldInstance->NotifyStealthStateChanged(*this, isStealth);
			}

			UpdateVisibilityAndView();
		}
	}

	void GameUnitS::UpdateVisibilityAndView()
	{
		auto *worldInstance = GetWorldInstance();
		if (!worldInstance)
		{
			return;
		}

		// Each subscriber tracks what its client actually knows (spawned / hidden), so the
		// edge detection lives there - this method just reports the current answer for
		// every subscriber in sight.
		ForEachSubscriberInSight([this](TileSubscriber &subscriber)
		{
			if (&subscriber.GetGameUnit() == this)
			{
				return;
			}

			subscriber.NotifyUnitVisibilityChanged(*this, CanBeSeenBy(subscriber.GetGameUnit()));
		});
	}

	void GameUnitS::TriggerProcEvent(SpellProcFlags eventFlags, GameUnitS *target, uint32 damage, uint32 procEx, uint8 school, bool isProc, uint64 familyFlags)
	{
		// Don't process procs from proc events to avoid infinite loops
		if (isProc)
		{
			return;
		}

		// Don't process procs if we're dead (except for death event)
		if (!IsAlive() && eventFlags != spell_proc_flags::Death)
		{
			return;
		}

		// Check all applied auras to see if they can proc
		for (const auto &aura : m_auras)
		{
			if (!aura->IsApplied() || !aura->CanProc())
			{
				continue;
			}

			// Try to handle the proc with each aura
			aura->HandleProc(eventFlags, procEx, target, damage, school, isProc, familyFlags);
		}
	}

	io::Writer &operator<<(io::Writer &w, GameUnitS const &object)
	{
		w << reinterpret_cast<GameObjectS const &>(object);
		w
			<< io::write<uint32>(object.m_bindMap)
			<< io::write<float>(object.m_bindPosition.x)
			<< io::write<float>(object.m_bindPosition.y)
			<< io::write<float>(object.m_bindPosition.z)
			<< io::write<float>(object.m_bindFacing.GetValueRadians());

		return w;
	}

	io::Reader &operator>>(io::Reader &r, GameUnitS &object)
	{
		// Read values
		r >> reinterpret_cast<GameObjectS &>(object);

		float facing;
		r >> io::read<uint32>(object.m_bindMap) >> io::read<float>(object.m_bindPosition.x) >> io::read<float>(object.m_bindPosition.y) >> io::read<float>(object.m_bindPosition.z) >> io::read<float>(facing);
		if (r)
		{
			object.m_bindFacing = Radian(facing);
		}

		return r;
	}
}
