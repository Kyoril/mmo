// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include <algorithm>
#include <cstdlib>

#include "game_server/spells/aura_container.h"

#include "game_server/objects/game_player_s.h"
#include "game_server/objects/game_unit_s.h"
#include "game_server/spells/spell_cast.h"
#include "base/clock.h"
#include "base/utilities.h"
#include "binary_io/vector_sink.h"
#include "proto_data/project.h"
#include "proto_data/trigger_helper.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"

namespace mmo
{
	std::optional<GameTime> GetAreaAuraPropagationTime(const GameTime duration, const GameTime remaining)
	{
		if (duration == 0)
		{
			return GameTime{ 0 };
		}

		if (remaining == 0)
		{
			return std::nullopt;
		}

		return remaining;
	}

	bool ShouldPropagateAreaAura(const bool onlyOneStackTotal, const bool targetHasSpell, const bool targetHasSpellFromCaster)
	{
		if (targetHasSpellFromCaster)
		{
			return false;
		}

		return !(onlyOneStackTotal && targetHasSpell);
	}

	namespace
	{
		bool IsHostileTargetType(const uint32 target)
		{
			switch (target)
			{
			case spell_effect_targets::NearbyEnemy:
			case spell_effect_targets::TargetEnemy:
			case spell_effect_targets::SourceAreaEnemy:
			case spell_effect_targets::TargetAreaEnemy:
			case spell_effect_targets::ConeEnemy:
			case spell_effect_targets::TargetSecondaryEnemy:
			case spell_effect_targets::LineEnemy:
				return true;

			default:
				return false;
			}
		}
	}

	AuraContainer::AuraContainer(GameUnitS& owner, const uint64 casterId, const proto::SpellEntry& spell, const GameTime duration, const uint64 itemGuid)
		: m_owner(owner)
		, m_casterId(casterId)
		, m_spell(spell)
		, m_duration(duration)
		, m_expirationCountdown(owner.GetTimers())
		, m_itemGuid(itemGuid)
		, m_areaAuraTick(owner.GetTimers())
		, m_stackingCategoryId(spell.stacking_category_id())
	{
		m_areaAuraTickConnection = m_areaAuraTick.ended.connect(this, &AuraContainer::HandleAreaAuraTick);

		// Apply proc chance
		m_procChance = m_spell.procchance();

		const auto caster = GetCaster();
		if (caster)
		{
			caster->ApplySpellMod(spell_mod_op::ChanceOfSuccess, spell.id(), m_procChance);
		}

		// Initialize proc charges if applicable
		if (m_spell.proccharges() > 0)
		{
			m_baseProcCharges = m_spell.proccharges();
			m_procCharges = m_baseProcCharges;
		}
	}

	AuraContainer::~AuraContainer()
	{
		m_expirationCountdown.Cancel();
		m_areaAuraTick.Cancel();

		if (m_applied)
		{
			SetApplied(false);
		}

		m_auras.clear();
	}

	void AuraContainer::AddAuraEffect(const proto::SpellEffect& effect, int32 basePoints)
	{
		// Check if this aura is an area aura and thus needs special handling
		if (effect.type() == spell_effects::ApplyAreaAura)
		{
			m_areaAura = true;
		}

		// Add aura to the list of effective auras
		m_auras.emplace_back(std::make_shared<AuraEffect>(
			*this,
			effect,
			m_owner.GetTimers(),
			basePoints));
	}

	void AuraContainer::SetApplied(bool apply, bool notify)
	{
		if ((m_applied && apply) ||
			(!m_applied && !apply))
		{
			return;
		}

		m_applied = apply;
		m_owner.MarkAurasChanged();
		m_owner.auraApplyChanged(*this, apply);

		if (notify && m_owner.GetWorldInstance())
		{
			// TODO: Flag this aura as updated so we only sync changed auras to units which already know about this unit's auras instead
			// of having to sync ALL unit auras over and over again

			// Auras changed, flag object for next update loop
			m_owner.GetWorldInstance()->AddObjectUpdate(m_owner);
		}

		// Does this aura expire?
		if (apply)
		{
			// Start ticking area auras
			if (IsAreaAura())
			{
				// Do an initial tick
				m_areaAuraTick.SetEnd(GetAsyncTimeMs() + constants::OneSecond);
			}

			m_ownerEventConnections += m_owner.takenDamage.connect(this, &AuraContainer::OnOwnerDamaged);

			// Register aura for proc events if needed
			if (CanProc() && !m_procRegistered)
			{
				// Register proc handlers based on which proc flags are set
				const uint32 procFlags = GetProcFlags();

				// Reset proc charges if applicable
				if (m_baseProcCharges > 0)
				{
					m_procCharges = m_baseProcCharges;
				}

				// Connect to the owner's proc events
				if (procFlags != 0)
				{
					// Connect to all applicable proc events
					// Specific proc connections would be added here based on proc flags
					// These would connect to GameUnitS event signals
					m_procRegistered = true;
				}
			}

			if (m_duration > 0)
			{
				if (!m_expiredConnection)
				{
					std::weak_ptr<AuraContainer> weakThis = weak_from_this();
					m_expiredConnection = m_expirationCountdown.ended += [weakThis]()
						{
							if (const auto strong = weakThis.lock())
							{
								strong->RemoveSelf();
							}
						};
				}

				const GameTime initialDuration = (m_initialRemainingTime > 0) ? m_initialRemainingTime : m_duration;
				m_initialRemainingTime = 0;

				m_expiration = GetAsyncTimeMs() + initialDuration;
				m_expirationCountdown.SetEnd(m_expiration);
			}
		}
		else
		{
			m_ownerEventConnections.disconnect();
			m_expirationCountdown.Cancel();
			m_expiredConnection.disconnect();

			// Stop ticking area aura update
			if (IsAreaAura())
			{
				m_areaAuraTick.Cancel();
			}

			// Clean up proc registration
			if (m_procRegistered)
			{
				m_procRegistered = false;
			}

			// "Disabled While Active" spells (e.g. Stealth) defer their cooldown: it does not begin
			// when the spell is cast, but only once the aura the spell placed on the caster fades -
			// whether that happens through expiry, an interrupt, a dispel or the player re-activating
			// the button to cancel it. Trigger the deferred cooldown now for the self-cast aura. The
			// world-instance check restricts this to genuine in-world removals (skipping teardown /
			// logout, where the owner is being destroyed).
			if (m_owner.GetWorldInstance() &&
				(m_spell.attributes(0) & spell_attributes::DisabledWhileActive) != 0)
			{
				if (GameUnitS* caster = GetCaster())
				{
					if (caster->GetGuid() == m_owner.GetGuid())
					{
						caster->StartDeferredSpellCooldown(m_spell);
					}
				}
			}

			RaiseRemovedTrigger();
		}

		for(const auto& aura : m_auras)
		{
			aura->HandleEffect(m_applied);
		}
	}

	bool AuraContainer::IsExpired() const
	{
		return m_duration > 0 && m_expiration <= GetAsyncTimeMs();
	}

	GameTime AuraContainer::GetRemainingTime() const
	{
		if (m_duration == 0)
		{
			// Aura does not expire.
			return 0;
		}

		const GameTime now = GetAsyncTimeMs();
		return m_expiration > now ? m_expiration - now : 0;
	}

	void AuraContainer::WriteAuraUpdate(io::Writer& writer) const
	{
		const uint32 now = GetAsyncTimeMs();
		writer << io::write<uint32>(m_spell.id());
		writer << io::write<uint32>(m_expiration > now ? m_expiration - now : 0);
		writer << io::write_packed_guid(m_casterId);

		writer << io::write<uint8>(m_auras.size());
		for (uint32 i = 0; i < m_auras.size(); ++i)
		{
			const auto& aura = m_auras[i];
			writer << io::write<int32>(aura->GetBasePoints());
		}
		writer << io::write<uint8>(static_cast<uint8>(m_stackCount));
	}

	bool AuraContainer::HasEffect(const AuraType type) const
	{
		for (const auto& aura : m_auras)
		{
			if (aura->GetType() == type)
			{
				return true;
			}
		}

		return false;
	}

	void AuraContainer::NotifyOwnerMoved()
	{
		if (!m_applied)
		{
			return;
		}

		// Should aura be removed when moving?
		if (m_spell.aurainterruptflags() & spell_aura_interrupt_flags::Move)
		{
			RemoveSelf();
		}
	}

	void AuraContainer::RaiseRemovedTrigger() const
	{
		// Passive auras are suspended and resumed (weapon requirements), which is not a removal.
		// Without a world instance the owner is being torn down.
		if (!m_owner.GetWorldInstance() || (m_spell.attributes(0) & spell_attributes::Passive) != 0)
		{
			return;
		}

		// Raised on the next tick: auras are removed while the owner's aura list is being changed,
		// and a trigger action may apply or remove auras itself.
		const std::weak_ptr<GameObjectS> weakOwner = m_owner.weak_from_this();
		m_owner.GetWorldInstance()->GetUniverse().Post([weakOwner, spellId = m_spell.id()]()
			{
				const auto owner = weakOwner.lock();
				if (!owner || !owner->GetWorldInstance())
				{
					return;
				}

				// An aura that was only refreshed is still there.
				auto& unit = owner->AsUnit();
				if (!unit.HasAuraSpell(spellId))
				{
					unit.RaiseTrigger(trigger_event::OnSpellAuraRemoved, { spellId }, nullptr);
				}
			});
	}

	void AuraContainer::RemoveSelf()
	{
		SetApplied(false);
		m_owner.RemoveAura(shared_from_this());
	}

	bool AuraContainer::ShouldRemoveAreaAuraDueToCasterConditions(const std::shared_ptr<GameUnitS>& caster, const uint64 ownerGroupId, const Vector3& position, const float range) const
	{
		// If caster pointer is invalid
		if (!caster)
		{
			return true;
		}

		// Must be a player
		if (!caster->IsPlayer())
		{
			return true;
		}

		const GamePlayerS& casterPlayer = caster->AsPlayer();

		// Must be in same group; group must be non-zero
		if (casterPlayer.GetGroupId() != ownerGroupId || ownerGroupId == 0)
		{
			return true;
		}

		// Must be friendly
		if (!casterPlayer.UnitIsFriendly(m_owner))
		{
			return true;
		}

		// Must be in range
		if (const float distanceSq = casterPlayer.GetSquaredDistanceTo(position, true); distanceSq > (range * range))
		{
			return true;
		}

		return false;
	}

	void AuraContainer::OnOwnerDamaged(GameUnitS* instigator, uint32 school, const DamageType type)
	{
		if (m_spell.aurainterruptflags() & spell_aura_interrupt_flags::Damage)
		{
			RemoveSelf();
			return;
		}

		if (m_spell.aurainterruptflags() & spell_aura_interrupt_flags::DirectDamage)
		{
			if (type != damage_type::Periodic)
			{
				RemoveSelf();
				return;
			}
		}

		if (m_spell.aurainterruptflags() & spell_aura_interrupt_flags::HitBySpell)
		{
			if (type == damage_type::MagicalAbility)
			{
				RemoveSelf();
				return;
			}
		}
	}

	void AuraContainer::HandleAreaAuraTick()
	{
		// Should only ever be active for players right now!
		ASSERT(m_owner.IsPlayer());
		ASSERT(m_applied);

		GamePlayerS& owner = m_owner.AsPlayer();
		const uint64 groupId = owner.GetGroupId();

		const auto* rangeType = owner.GetProject().ranges.getById(m_spell.rangetype());
		ASSERT(rangeType);

		const float range = rangeType->range();
		const Vector3& position = m_owner.GetPosition();

		// Check if this is our area aura or if we got this from someone else
		if (GetCasterId() == m_owner.GetGuid())
		{
			// It's our own aura
			if (groupId != 0)
			{
				// Search for nearby party members and apply the aura to them
				m_owner.GetWorldInstance()->GetUnitFinder().FindUnits(Circle(position.x, position.z, range), [&owner, this](GameUnitS& unit) -> bool
					{
						// Skip ourselves!
						if (unit.GetGuid() == owner.GetGuid())
						{
							return true;
						}

						// Only players
						if (!unit.IsPlayer())
						{
							return true;
						}

						// Must be in the same group and friendly
						if (GamePlayerS& player = unit.AsPlayer(); player.GetGroupId() == owner.GetGroupId() && player.UnitIsFriendly(owner))
						{
							// Skip if the target has it from this caster. A single-stack spell must also not
							// replace another caster's aura of the same spell, or it would wipe their source aura.
							const bool onlyOneStackTotal = m_spell.attributes_size() > 0 && (m_spell.attributes(0) & spell_attributes::OnlyOneStackTotal) != 0;
							if (ShouldPropagateAreaAura(onlyOneStackTotal, player.HasAuraSpell(m_spell.id()), player.HasAuraSpellFromCaster(m_spell.id(), m_casterId)))
							{
								// Copies expire together with our aura instead of restarting its duration
								const std::optional<GameTime> propagationTime = GetAreaAuraPropagationTime(m_duration, GetRemainingTime());
								if (!propagationTime)
								{
									return true;
								}

								// Apply the aura
								auto container = std::make_shared<AuraContainer>(player, m_casterId, m_spell, m_duration, m_itemGuid);
								if (*propagationTime > 0)
								{
									container->SetInitialRemainingTime(*propagationTime);
								}

								for (const auto& effect : m_auras)
								{
									container->AddAuraEffect(effect->GetEffect(), effect->GetUnscaledBasePoints());
								}

								// A copy of a stack-scaled aura carries the source's magnitude
								if (ScalesWithStacks())
								{
									container->SetStackCount(m_stackCount);
								}
								player.ApplyAura(std::move(container));
							}
						}

						return true;
					});
			}
		}
		else
		{
			// It's from someone else; check if we should remove it
			const std::shared_ptr<GameUnitS> caster = m_caster.lock();
			if (ShouldRemoveAreaAuraDueToCasterConditions(caster, groupId, position, range))
			{
				RemoveSelf();
				return;
			}
		}

		m_areaAuraTick.SetEnd(GetAsyncTimeMs() + constants::OneSecond);
	}

	uint32 AuraContainer::GetSpellId() const
	{
		return m_spell.id();
	}

	int32 AuraContainer::GetMaximumBasePoints(const AuraType type) const
	{
		int32 threshold = 0;

		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			if (it->get()->GetType() != type)
			{
				continue;
			}

			threshold = std::max(it->get()->GetBasePoints(), threshold);
		}

		return threshold;
	}

	int32 AuraContainer::GetMinimumBasePoints(AuraType type) const
	{
		int32 threshold = 0;

		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			if (it->get()->GetType() != type)
			{
				continue;
			}

			threshold = std::min(it->get()->GetBasePoints(), threshold);
		}

		return threshold;
	}

	float AuraContainer::GetTotalMultiplier(const AuraType type) const
	{
		float multiplier = 1.0f;

		for (auto it = m_auras.begin(); it != m_auras.end(); ++it)
		{
			if (it->get()->GetType() != type)
			{
				continue;
			}

			multiplier *= (100.0f + static_cast<float>(it->get()->GetBasePoints())) / 100.0f;
		}

		return multiplier;
	}

	AuraApplicationResult AuraContainer::ShouldOverwriteAura(const AuraContainer& other) const
	{
		// NOTE: If we return Replace here, the other aura will be removed and replaced by this aura container instead

		// Same aura instance is always a replace
		if (&other == this)
		{
			return AuraApplicationResult::Replace;
		}

		const SpellStackingRule rule = static_cast<SpellStackingRule>(m_spell.stacking_rule());
		const bool sameBaseSpellId = HasSameBaseSpellId(other.GetSpell());
		const bool sameSpellId = sameBaseSpellId || (other.GetSpellId() == GetSpellId());
		const bool onlyOneStackTotal = (m_spell.attributes(0) & spell_attributes::OnlyOneStackTotal) != 0;
		const bool sameCaster = other.GetCasterId() == GetCasterId();
		const bool sameItem = other.GetItemGuid() == GetItemGuid();

		switch (rule)
		{
		case SpellStackingRule::UniquePerTarget:
			// Only one instance of this spell allowed on the target regardless of caster
			if (sameBaseSpellId)
			{
				return AuraApplicationResult::Replace;
			}
			return AuraApplicationResult::Reject;

		case SpellStackingRule::UniquePerCaster:
			// One instance per caster; different casters may both have their copy
			if (sameBaseSpellId && sameCaster)
			{
				return AuraApplicationResult::Replace;
			}
			return AuraApplicationResult::Reject;

		case SpellStackingRule::StackablePerCaster:
			// Fully stacking: never evict an existing aura
			return AuraApplicationResult::Reject;

		case SpellStackingRule::SingleTargetPerCaster:
			// Pre-loop eviction of the previous target is handled in ApplyAura.
			// Inside the loop on this target, treat like UniquePerCaster.
			if (sameBaseSpellId && sameCaster)
			{
				return AuraApplicationResult::Replace;
			}
			return AuraApplicationResult::Reject;

		case SpellStackingRule::CategoryExclusive:
			// Category-level scan is owned by S03; per-spell entry, just reject here.
			return AuraApplicationResult::Reject;

		default:
			// Default (0): legacy behaviour — same caster+spell+item overwrites; OnlyOneStackTotal overrides cross-caster
			if (sameCaster && sameSpellId && sameItem)
			{
				return AuraApplicationResult::Replace;
			}

			if (sameSpellId && !sameCaster && onlyOneStackTotal)
			{
				return AuraApplicationResult::Replace;
			}

			return AuraApplicationResult::Reject;
		}
	}

	bool AuraContainer::YieldsToStrongerAura(const AuraContainer& other) const
	{
		if (static_cast<SpellStackingRule>(m_spell.stacking_rule()) != SpellStackingRule::UniquePerTarget ||
			other.GetSpellId() != GetSpellId() ||
			other.GetCasterId() == GetCasterId())
		{
			return false;
		}

		bool otherIsStronger = false;
		for (const auto& effect : m_auras)
		{
			for (const auto& otherEffect : other.m_auras)
			{
				if (effect->GetEffect().index() != otherEffect->GetEffect().index())
				{
					continue;
				}

				// Reductions have negative base points
				const int32 strength = std::abs(effect->GetBasePoints());
				const int32 otherStrength = std::abs(otherEffect->GetBasePoints());
				if (strength > otherStrength)
				{
					return false;
				}

				otherIsStronger = otherIsStronger || otherStrength > strength;
			}
		}

		return otherIsStronger;
	}

	bool AuraContainer::HasSameBaseSpellId(const proto::SpellEntry& spell) const
	{
		// Determine the effective base-spell IDs for both sides.
		// A baseid of 0 means the spell itself is the base (rank 1 / standalone).
		const uint32 myBaseId    = (GetBaseSpellId() != 0) ? GetBaseSpellId() : GetSpellId();
		const uint32 otherBaseId = (spell.baseid()   != 0) ? spell.baseid()   : spell.id();

		return myBaseId == otherBaseId;
	}

	GameUnitS* AuraContainer::GetCaster() const
	{
		const std::shared_ptr<GameUnitS> strongCaster = m_caster.lock();
		if (!strongCaster)
		{
			if (!m_owner.GetWorldInstance())
			{
				return nullptr;
			}

			if (GameUnitS* caster = m_owner.GetWorldInstance()->FindByGuid<GameUnitS>(m_casterId))
			{
				// The world can still list a caster that is being destroyed (e.g. the aura's own
				// owner, clearing its auras in its destructor): shared_from_this would throw there.
				auto strongFound = std::static_pointer_cast<GameUnitS>(caster->weak_from_this().lock());
				if (!strongFound)
				{
					return nullptr;
				}

				m_caster = strongFound;
				return caster;
			}

			return nullptr;
		}
		
		return strongCaster.get();
	}

	bool AuraContainer::IsHostileTargetAura() const
	{
		for (const auto& aura : m_auras)
		{
			if (!aura)
			{
				continue;
			}

			if (IsHostileTargetType(aura->GetEffect().targeta()))
			{
				return true;
			}
		}

		return false;
	}

	bool AuraContainer::HandleProc(uint32 procFlags, uint32 procEx, GameUnitS* target, uint32 damage, uint8 school, bool triggerByAura, uint64 familyFlags)
	{
		// First check if the aura can proc at all
		if (!IsApplied() || !CanProc())
		{
			return false;
		}

		// Check if we already triggered by another proc to avoid infinite loops
		if (triggerByAura)
		{
			return false;
		}

		// Check cooldown
		if (GetProcCooldown() > 0)
		{
			const uint32 currentTime = GetAsyncTimeMs();
			if (currentTime < m_lastProcTime + GetProcCooldown())
			{
				return false;
			}
		}

		// Check if this proc type matches our proc flags
		if (!CheckProcFlags(procFlags))
		{
			return false;
		}

		// Check if the school matches if a specific school was specified
		if (GetProcSchool() != 0 && school != 0 && GetProcSchool() != school)
		{
			return false;
		}

		// Check proc family flags if applicable
		if (GetProcFamily() != 0 && !CheckProcFamilyFlags(familyFlags))
		{
			return false;
		}

		// Roll the proc chance
		const uint32 procChance = GetProcChance();
		if (procChance == 0)
		{
			return false;
		}

		// Check additional proc flags
		if (GetProcFlagsEx() != spell_proc_flags_ex::None)
		{
			// No match - ignore. This check does something like "Only on crit / dodge / parry etc.)
			if ((GetProcFlagsEx() & procEx) == 0)
			{
				return false;
			}
		}
		else if ((procEx & proc_ex_flags::AvoidAttack) != 0 && (procEx & proc_ex_flags::SuccessHit) == 0)
		{
			// Avoided swings raise proc events too, but only procs that ask for the avoidance
			// (procexflags Miss / Dodge / Parry) react to them: "when hit" procs stay on hits.
			return false;
		}

		// ProcOncePerCast: a multi-target spell raises one proc event per target hit, but the aura
		// gets a single attempt per cast (recorded even if the roll below fails).
		if (m_spell.attributes_size() > 1 && (m_spell.attributes(1) & spell_attributes_b::ProcOncePerCast) != 0)
		{
			const uint64 castSerial = m_owner.GetCurrentCastSerial();
			if (castSerial != 0)
			{
				if (castSerial == m_lastProcCastSerial)
				{
					return false;
				}
				m_lastProcCastSerial = castSerial;
			}
		}

		// Random roll (0-100)
		std::uniform_real_distribution<float> distribution(0.0f, 100.0f);
		const float roll = distribution(randomGenerator);
		if (roll > static_cast<float>(procChance))
		{
			return false;  // Failed the proc chance roll
		}

		// We passed all checks - the proc will activate!
		m_lastProcTime = GetAsyncTimeMs();

		// Execute the proc effects
		ExecuteProcEffects(target);

		// If we have charges, decrease them and check if we need to remove the aura. Charges of spell
		// modifiers are used by casts, not by their hits.
		if (m_baseProcCharges > 0 && !HasChargedSpellMods())
		{
			if (m_procCharges > 0)
			{
				--m_procCharges;

				// If charges are depleted, remove the aura
				if (m_procCharges == 0)
				{
					RemoveSelf();
					return true;
				}
			}
		}

		return true;
	}

	bool AuraContainer::CheckProcFlags(uint32 eventFlags) const
	{
		// If no proc flags set on aura, it can't proc
		if (GetProcFlags() == 0)
		{
			return false;
		}

		// Check if any of the event flags match our proc flags
		return (GetProcFlags() & eventFlags) != 0;
	}

	bool AuraContainer::CheckProcFamilyFlags(uint64 familyFlags) const
	{
		// If no proc family flags set on the aura, any spell can trigger
		if (GetProcFamily() == 0)
		{
			return true;
		}

		// The aura restricts its proc family, so the triggering spell must carry a matching
		// family flag; spells without family flags never match a restricted proc.
		return (m_spell.procfamily() & familyFlags) != 0;
	}

	void AuraContainer::ExecuteProcEffects(GameUnitS* target)
	{
		// Check each aura effect to see if it's a proc effect
		for (const auto& aura : m_auras)
		{
			aura->HandleProcEffect(target);
		}
	}

	bool AuraContainer::HasChargedSpellMods() const
	{
		return m_baseProcCharges > 0 && std::any_of(m_auras.begin(), m_auras.end(),
			[](const std::shared_ptr<AuraEffect>& effect) { return effect->IsSpellModifier(); });
	}

	void AuraContainer::UseSpellModCharge(const uint32 notedGrantCount)
	{
		if (!m_applied)
		{
			return;
		}

		if (const uint32 gained = m_grantCount - notedGrantCount; gained > 0)
		{
			// Stack policy 0 fills up all stacks at once, see RefreshAura.
			if (m_spell.stack_reset_policy() != 0u)
			{
				ChangeStackCount(std::min(m_stackCount, gained));
			}
			return;
		}

		if (m_procCharges > 0)
		{
			--m_procCharges;
		}

		if (m_procCharges == 0)
		{
			RemoveSelf();
		}
	}

	void AuraContainer::TakeOverPeriodicStrength(const AuraContainer& incoming)
	{
		m_castSpellMods = incoming.m_castSpellMods;

		for (const auto& effect : m_auras)
		{
			for (const auto& incomingEffect : incoming.m_auras)
			{
				if (effect->GetEffect().index() == incomingEffect->GetEffect().index())
				{
					effect->TakeOverPeriodicStrength(*incomingEffect);
				}
			}
		}
	}

	void AuraContainer::RefreshAura(const proto::SpellEntry& incomingSpell)
	{
		++m_grantCount;
		m_procCharges = m_baseProcCharges;
		m_owner.MarkAurasChanged();

		// Duration extension: remaining + base_duration, capped at effectiveMax
		const GameTime now = static_cast<GameTime>(GetAsyncTimeMs());
		const GameTime remaining = (m_expiration > now) ? (m_expiration - now) : 0;
		const GameTime effectiveMax = (incomingSpell.maxduration() > 0)
			? static_cast<GameTime>(incomingSpell.maxduration())
			: m_duration;
		const GameTime newExpiration = now + std::min(remaining + m_duration, effectiveMax);
		m_expiration = newExpiration;
		m_expirationCountdown.SetEnd(m_expiration);

		// Periodic effects budget their ticks from the duration; extend them to the new expiration
		for (const auto& aura : m_auras)
		{
			aura->OnDurationRefreshed(m_expiration);
		}

		// Stack count update: policy 0 = GrantReset (reset to max), else increment up to max
		const uint32 maxStacks = (incomingSpell.stackamount() > 0) ? incomingSpell.stackamount() : 1u;
		const bool grantReset = (incomingSpell.stack_reset_policy() == 0u);
		if (grantReset)
		{
			ChangeStackCount(maxStacks);
		}
		else
		{
			ChangeStackCount(std::min(m_stackCount + 1u, maxStacks));
		}
	}

	void AuraContainer::SetStackCount(const uint32 stackCount)
	{
		ChangeStackCount((stackCount < 1) ? 1 : stackCount);
	}

	bool AuraContainer::ScalesWithStacks() const
	{
		return m_spell.attributes_size() > 1 && (m_spell.attributes(1) & spell_attributes_b::ScaleWithStacks) != 0;
	}

	void AuraContainer::ChangeStackCount(const uint32 stackCount)
	{
		if (stackCount == m_stackCount)
		{
			return;
		}

		m_owner.MarkAurasChanged();

		// Not applied yet (restore, propagation) or one stack's magnitude regardless of count:
		// nothing on the owner caches the old magnitude.
		if (!m_applied || !ScalesWithStacks())
		{
			m_stackCount = stackCount;
			return;
		}

		// The maximum health may drop for a moment while the magnitude is exchanged. Only the final
		// maximum caps the current health. Health regenerated so far has to be in the remembered value.
		m_owner.SettleRegeneration();
		const uint32 health = m_owner.GetHealth();

		// Un-apply at the old magnitude first: spell mods are removed by matching their value.
		for (const auto& aura : m_auras)
		{
			if (aura->CachesMagnitude())
			{
				aura->HandleEffect(false);
			}
		}

		m_stackCount = stackCount;

		for (const auto& aura : m_auras)
		{
			if (aura->CachesMagnitude())
			{
				aura->HandleEffect(true);
			}
		}

		m_owner.Set<uint32>(object_fields::Health, std::min(health, m_owner.GetMaxHealth()));
	}
}
