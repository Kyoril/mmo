// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_player_s.h"

#include "game_server/glide_item_stats.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <utility>

#include "game_item_s.h"
#include "quest_status_data.h"
#include "game_server/quest_chain_gating.h"
#include "game_server/quest_class_xp.h"
#include "game_server/quest_reset.h"
#include "game_server/pets/pet_manager.h"
#include "game_server/spells/weapon_requirement.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "base/utilities.h"
#include "proto_data/project.h"
#include "proto_data/trigger_event_filter.h"
#include "game/attribute_stages.h"
#include "game/character_customization/character_height.h"
#include "game/damage_school.h"
#include "game/emote_defs.h"
#include "game/id_mask.h"
#include "game/item.h"
#include "game/spell.h"
#include "game/talent_rank_gate.h"
#include "game/aura.h"
#include "game/traversal.h"

namespace mmo
{
	io::Writer &operator<<(io::Writer &w, const QuestStatusData &object)
	{
		return w
			   << io::write<uint8>(object.status)
			   << io::write<uint8>(object.explored)
			   << io::write<uint32>(object.expiration)
			   << io::write_range(object.creatures);
	}

	io::Reader &operator>>(io::Reader &r, QuestStatusData &object)
	{
		return r >> io::read<uint8>(object.status) >> io::read<uint8>(object.explored) >> io::read<uint32>(object.expiration) >> io::read_range(object.creatures);
	}

	GamePlayerS::GamePlayerS(const proto::Project &project, TimerQueue &timerQueue)
		: GameUnitS(project, timerQueue), m_inventory(*this), m_breathCountdown(timerQueue), m_vigorCountdown(timerQueue), m_weaponRevalidationCountdown(timerQueue)
	{
		m_onBreathTimer = m_breathCountdown.ended.connect(this, &GamePlayerS::OnBreathTimer);
		m_onVigorTimer = m_vigorCountdown.ended.connect(this, &GamePlayerS::OnVigorTimer);
		m_onWeaponRevalidation = m_weaponRevalidationCountdown.ended.connect(this, &GamePlayerS::RefreshWeaponBoundAuras);

		// Entering a world (login, map change) starts at full Vigor.
		m_onSpawnedVigor = spawned.connect([this](WorldInstance&)
		{
			ResetVigor();

			// And with full breath, unless the character was diving while it changed the shard. It does not
			// run down before the first movement the client sends: behind the loading screen nobody could
			// see it, and nobody could surface. A swimmer sends its position all the time.
			const GameTime now = GetAsyncTimeMs();
			m_breath.Reset(now);
			SetBreathState(false);
			if (m_breathOnSpawn)
			{
				m_breath.SetCurrent(now, *m_breathOnSpawn * m_breath.GetMax());
				m_breathOnSpawn.reset();
			}
			OnBreathTransition();

			// Weapon-bound auras restored on login are checked even if no weapon slot item is applied.
			m_weaponRevalidationCountdown.SetEnd(GetAsyncTimeMs());
		});

		// Auto-reward checks scheduled before the player entered a world (e.g. for quests loaded
		// as Complete on login) are flushed once the player spawns.
		m_onSpawnedAutoReward = spawned.connect([this](WorldInstance&)
		{
			const auto pending = std::move(m_pendingAutoRewardChecks);
			m_pendingAutoRewardChecks.clear();
			for (const uint32 questId : pending)
			{
				ScheduleAutoRewardCheck(questId);
			}
		});

		// A persistent pet that was summoned when the character left its last world (logout, map
		// change) comes back.
		m_onSpawnedPets = spawned.connect([this](WorldInstance&)
		{
			ResummonPersistentPet();
		});
	}

	void GamePlayerS::Initialize()
	{
		GameUnitS::Initialize();

		// Per default players regenerate both
		m_regeneration = regeneration_flags::Health | regeneration_flags::Power;

		// Initialize some default values
		Set<int32>(object_fields::MaxLevel, 5, false);
		Set<int32>(object_fields::Xp, 0, false);
		Set<int32>(object_fields::NextLevelXp, 400, false);
		Set<int32>(object_fields::Level, 1, false);
		Set(object_fields::TalentPoints, 0);

		m_attributePointEnhancements.fill(0);
		m_attributePointsSpent.fill(0);
		for (uint32 i = 0; i < MaxAttributes; ++i)
		{
			SetAttributeCost(i, 1);
		}

		Set<uint32>(object_fields::AvailableAttributePoints, 0, false);

		// No Vigor until a traversal spell is known.
		m_vigor.Reset(GetAsyncTimeMs(), 0.0f);
		Set<float>(object_fields::Vigor, 0.0f, false);
		Set<float>(object_fields::MaxVigor, 0.0f, false);

		const auto& combatSettings = GetCombatSettings();
		BreathSettings breathSettings;
		breathSettings.durationSeconds = combatSettings.breath_duration_seconds();
		breathSettings.refillSeconds = combatSettings.breath_refill_seconds();
		breathSettings.drownIntervalMs = combatSettings.drowning_interval_ms();
		breathSettings.submergeDepth = combatSettings.breath_submerge_depth();
		breathSettings.surfaceDepth = combatSettings.breath_surface_depth();
		m_breath.Configure(GetAsyncTimeMs(), breathSettings);
		Set<float>(object_fields::Breath, m_breath.GetMax(), false);
		Set<float>(object_fields::MaxBreath, m_breath.GetMax(), false);
		Set<float>(object_fields::BreathRate, 0.0f, false);
	}

	GamePlayerS::~GamePlayerS()
	{
		// Removing a DrainVigor aura reports to m_vigor. GameUnitS's destructor clears the remaining
		// auras when this part of the object is already gone, so these go while it still exists.
		RemoveAurasByType(aura_type::DrainVigor);
		m_vigorCountdown.Cancel();

		// The same goes for auras which report to m_breath.
		RemoveAurasByType(aura_type::ModMaxBreathPct);
		RemoveAurasByType(aura_type::WaterBreathing);
		m_breathCountdown.Cancel();
		m_weaponRevalidationCountdown.Cancel();
	}

	void GamePlayerS::OnProficiencyAdded(const uint32 proficiencyId)
	{
		// A suspended weapon-bound talent resumes once the equipped weapon becomes usable.
		m_weaponRevalidationCountdown.SetEnd(GetAsyncTimeMs());
	}

	bool GamePlayerS::CanUseTraversal(const uint32 spellId) const
	{
		if (spellId == traversal_spells::Glider && !HasGliderEquipped())
		{
			return false;
		}

		return m_vigor.GetMax() > 0.0f && HasSpell(spellId);
	}

	bool GamePlayerS::HasGliderEquipped() const
	{
		return Get<uint64>(object_fields::GliderSlot) != 0;
	}

	void GamePlayerS::SetVigorGliding(const bool gliding, const bool inUpdraft)
	{
		if (gliding && !m_vigor.IsGliding())
		{
			m_vigorExhaustedSignalled = false;
		}

		m_vigor.SetGliding(GetAsyncTimeMs(), gliding, inUpdraft);
		OnVigorTransition();
	}

	void GamePlayerS::EndGlide()
	{
		m_movementInfo.movementFlags &= ~movement_flags::Gliding;

		if (m_vigor.IsGliding())
		{
			SetVigorGliding(false, false);
		}
	}

	void GamePlayerS::OnTeleporting()
	{
		GameUnitS::OnTeleporting();

		// A teleport ends a glide: the client arrives falling with the glider closed.
		EndGlide();
	}

	void GamePlayerS::ModifyVigorDrain(const int32 perSecond, const bool apply)
	{
		m_vigorAuraDrain += apply ? perSecond : -perSecond;
		if (apply)
		{
			m_vigorExhaustedSignalled = false;
		}

		// SetExtraDrain settles at the old drain first.
		m_vigor.SetExtraDrain(GetAsyncTimeMs(), static_cast<float>(std::max(0, m_vigorAuraDrain)));
		OnVigorTransition();
	}

	void GamePlayerS::OnVigorTransition()
	{
		const GameTime now = GetAsyncTimeMs();
		m_vigor.Settle(now);

		if (!m_vigor.IsEmpty(now))
		{
			m_vigorExhaustedSignalled = false;
		}

		// Between transitions the client predicts Vigor itself, so the field only changes here.
		Set<float>(object_fields::Vigor, m_vigor.GetCurrent(now));

		GameTime next = 0;
		const GameTime emptyTime = m_vigor.GetEmptyTime(now);
		if (emptyTime != 0 && !m_vigorExhaustedSignalled)
		{
			next = emptyTime;
		}

		const GameTime fullTime = m_vigor.GetFullTime(now);
		if (fullTime != 0 && (next == 0 || fullTime < next))
		{
			next = fullTime;
		}

		if (next == 0)
		{
			m_vigorCountdown.Cancel();
		}
		else
		{
			m_vigorCountdown.SetEnd(next);
		}
	}

	void GamePlayerS::ModifyMaxBreath(const int32 percent, const bool apply)
	{
		m_breathAuraPercent += apply ? percent : -percent;
		m_breath.SetMaxPercent(GetAsyncTimeMs(), static_cast<float>(m_breathAuraPercent));
		OnBreathTransition();
	}

	void GamePlayerS::ModifyWaterBreathing(const bool apply)
	{
		if (apply)
		{
			++m_waterBreathingAuras;
		}
		else if (m_waterBreathingAuras > 0)
		{
			--m_waterBreathingAuras;
		}

		SetBreathState(m_breath.IsSubmerged());
	}

	void GamePlayerS::SetGodmode(const bool enable)
	{
		GameUnitS::SetGodmode(enable);
		SetBreathState(m_breath.IsSubmerged());
	}

	void GamePlayerS::UpdateBreath()
	{
		// The server measures the depth itself. What the client says about swimming does not matter.
		float depth = -1.0f;
		if (m_worldInstance)
		{
			float surfaceY = 0.0f;
			const MapData* mapData = m_worldInstance->GetMapData();
			if (mapData && mapData->GetWaterSurface(m_movementInfo.position, surfaceY))
			{
				depth = surfaceY - m_movementInfo.position.y;
			}
		}

		ApplyWaterDepth(depth);
	}

	void GamePlayerS::ApplyWaterDepth(const float depth)
	{
		SetBreathState(IsUnderWater(depth, m_breath.IsSubmerged(), m_breath.GetSettings()));
	}

	void GamePlayerS::SetBreathState(const bool submerged)
	{
		const bool disabled = m_waterBreathingAuras > 0 || IsGodmode() || !IsAlive();
		if (disabled == m_breath.IsDisabled() && submerged == m_breath.IsSubmerged())
		{
			return;
		}

		const GameTime now = GetAsyncTimeMs();
		m_breath.SetDisabled(now, disabled);
		m_breath.SetSubmerged(now, submerged);
		OnBreathTransition();
	}

	void GamePlayerS::OnBreathTransition()
	{
		// Between transitions the client goes on with the rate, so the fields only change here.
		const GameTime now = GetAsyncTimeMs();
		Set<float>(object_fields::Breath, m_breath.GetCurrent(now));
		Set<float>(object_fields::MaxBreath, m_breath.IsDisabled() ? 0.0f : m_breath.GetMax());
		Set<float>(object_fields::BreathRate, m_breath.GetRate(now));

		if (const GameTime next = m_breath.GetNextEventTime(now); next != 0)
		{
			m_breathCountdown.SetEnd(next);

			// Regeneration would outweigh the drowning at low levels
			if (m_breath.IsSubmerged() && m_breath.GetCurrent(now) <= 0.0f)
			{
				PauseHealthRegeneration(next);
			}
		}
		else
		{
			m_breathCountdown.Cancel();
		}
	}

	void GamePlayerS::OnBreathTimer()
	{
		const uint32 hits = m_breath.ConsumeDrowningHits(GetAsyncTimeMs());
		for (uint32 i = 0; i < hits && IsAlive(); ++i)
		{
			const float share = GetCombatSettings().drowning_damage_percent() / 100.0f;
			const uint32 damage = static_cast<uint32>(std::ceil(static_cast<float>(GetMaxHealth()) * share));
			if (const uint32 dealt = Damage(damage, static_cast<uint32>(DamageSchool::Physical), nullptr, damage_type::PhysicalAbility); dealt > 0)
			{
				EnvironmentalDamageLog(GetGuid(), dealt, environmental_damage_type::Drowning);
			}
		}

		OnBreathTransition();
	}

	float GamePlayerS::ComputeMaxVigor() const
	{
		// The glider spell is a base spell every character knows; it only counts with a glider on.
		const bool canGlide = HasSpell(traversal_spells::Glider) && HasGliderEquipped();
		const bool knowsTraversal = canGlide || HasSpell(traversal_spells::Dash);
		return knowsTraversal ? m_vigor.GetSettings().maxVigor : 0.0f;
	}

	void GamePlayerS::UpdateMaxVigor()
	{
		const float maxVigor = ComputeMaxVigor();
		m_vigor.SetMax(GetAsyncTimeMs(), maxVigor);
		ApplyVigorOnSpawn();
		Set<float>(object_fields::MaxVigor, maxVigor);
		OnVigorTransition();
	}

	void GamePlayerS::ApplyVigorOnSpawn()
	{
		if (m_vigorOnSpawn && m_vigor.GetMax() > 0.0f)
		{
			m_vigor.SetCurrent(GetAsyncTimeMs(), *m_vigorOnSpawn);
			m_vigorOnSpawn.reset();
		}
	}

	void GamePlayerS::ResetVigor()
	{
		const GameTime now = GetAsyncTimeMs();
		m_vigorExhaustedSignalled = false;
		m_vigor.Reset(now, ComputeMaxVigor());
		m_vigor.SetInCombat(now, IsInCombat());
		ApplyVigorOnSpawn();
		Set<float>(object_fields::MaxVigor, m_vigor.GetMax());
		OnVigorTransition();
	}

	void GamePlayerS::OnVigorTimer()
	{
		const GameTime now = GetAsyncTimeMs();
		m_vigor.Settle(now);

		if (m_vigor.IsDraining() && m_vigor.IsEmpty(now) && !m_vigorExhaustedSignalled)
		{
			m_vigorExhaustedSignalled = true;

			// Ends Dash and every other drain aura. A glide is closed by the exhausted listener.
			RemoveAurasByType(aura_type::DrainVigor);
			m_vigor.exhausted();
		}

		OnVigorTransition();
	}

	void GamePlayerS::OnCombatStateChanging(const bool inCombat)
	{
		m_vigor.SetInCombat(GetAsyncTimeMs(), inCombat);
		OnVigorTransition();
	}

	void GamePlayerS::OnSpellUnlearned(const proto::SpellEntry& spell)
	{
		spellUnlearned(*this, spell);

		if (spell.id() == traversal_spells::Glider || spell.id() == traversal_spells::Dash)
		{
			UpdateMaxVigor();
		}
	}

	void GamePlayerS::WriteObjectUpdateBlock(io::Writer &writer, const FieldFilter& filter, bool creation, bool spawned) const
	{
		GameUnitS::WriteObjectUpdateBlock(writer, filter, creation, spawned);

		// Apply configuration
		if (creation)
		{
			writer << m_configuration;
		}
	}

	void GamePlayerS::RaiseTrigger(trigger_event::Type e, const std::vector<uint32> &data, GameUnitS *triggeringUnit)
	{
		// Player characters have no template entry to carry a trigger list the way creatures
		// (UnitEntry.triggers) and objects (ObjectEntry.triggers) do, so a player trigger is found
		// by its PlayerTrigger flag. Project keeps those pre-bucketed by event, so this is one
		// array index and then a walk of a bucket that is empty for every event nothing listens
		// for -- which is the case for almost every raise.
		const auto& candidates = GetProject().GetPlayerTriggers(e);
		if (candidates.empty())
		{
			return;
		}

		for (const auto* triggerEntry : candidates)
		{
			for (const auto& triggerEvent : triggerEntry->newevents())
			{
				if (triggerEvent.type() != e)
				{
					continue;
				}

				if (proto::TriggerEventDataMatches(triggerEvent, data))
				{
					// At most once per raise, even when the trigger lists several events of this
					// type (how "at level 10 or level 20" is expressed).
					unitTrigger(std::cref(*triggerEntry), std::ref(*this), triggeringUnit);
					break;
				}
			}
		}
	}

	void GamePlayerS::RaiseTrigger(trigger_event::Type e, GameUnitS *triggeringUnit)
	{
		RaiseTrigger(e, {}, triggeringUnit);
	}

	void GamePlayerS::OnItemAdded(uint16 slot, uint16 amount, bool wasLooted, bool wasCreated)
	{
		if (!m_netPlayerWatcher)
		{
			return;
		}

		m_netPlayerWatcher->OnItemAdded(slot, amount, wasLooted, wasCreated);
	}

	void GamePlayerS::LootObject(std::weak_ptr<GameObjectS> lootObject)
	{
		m_lootObject = lootObject;

		if (m_netPlayerWatcher)
		{
			m_netPlayerWatcher->OnObjectLoot();
		}
	}

	void GamePlayerS::InitializeTalents(const std::map<uint32, uint8> &talentRanks)
	{
		// Ensure we start fresh
		ASSERT(m_talents.empty());

		// TODO: Remove all spells which we should not be able to know at this point?

		uint32 talentPoints = m_totalTalentPointsAtLevel;
		bool resetTalents = false;

		// Sort talents by row first
		std::vector<std::pair<uint32, uint8>> sortedTalents(talentRanks.begin(), talentRanks.end());
		std::sort(sortedTalents.begin(), sortedTalents.end(),
				  [this](const std::pair<uint32, uint8> &a, const std::pair<uint32, uint8> &b)
				  {
					  const auto &talentA = m_project.talents.getById(a.first);
					  const auto &talentB = m_project.talents.getById(b.first);
					  if (!talentA || !talentB)
					  {
						  return false; // If either talent is invalid, do not sort
					  }
					  return talentA->row() < talentB->row();
				  });

		for (const auto &[talentId, rank] : sortedTalents)
		{
			// Ensure this talent exists
			if (!m_project.talents.getById(talentId))
			{
				WLOG("Found unknown talent in character talent data - resetting talents")
				resetTalents = true;
				break;
			}

			// The talent data may have been redesigned since the talents were saved: a rank that no
			// longer exists or a talent that became a placeholder would silently refund its points
			// while the old rank spell stays learned. Reset instead, which unlearns every talent spell.
			const auto* talentEntry = m_project.talents.getById(talentId);
			if (rank >= talentEntry->ranks_size() || talentEntry->placeholder())
			{
				WLOG("Character talent " << talentId << " rank " << static_cast<uint32>(rank) << " is no longer learnable - resetting talents");
				resetTalents = true;
				break;
			}

			// Learning this rank costs this much talent points
			const uint32 talentPointCost = rank + 1;
			if (talentPointCost > talentPoints)
			{
				WLOG("Player does not have enough talent points to learn talents set in database - resetting talents");
				m_talents.clear();
				break;
			}

			// Reduce cost for log and learn the respective rank. We restore directly at the saved rank and
			// skip gameplay gates (prerequisites / points-spent-in-tab) since the saved data was valid when
			// stored and the restore order does not necessarily respect prerequisite chains.
			talentPoints -= talentPointCost;
			LearnTalent(talentId, rank, false);
		}

		if (resetTalents)
		{
			// This ensures that all spells are also unlearned which might have been learned already
			ResetTalents();
			return;
		}

		// The restore may have stopped early and dropped all talents (point budget exceeded) after some
		// talents already activated their follow-up ranks.
		RefreshTalentGatedSpells();

		DLOG("Initialize talents. Talent points spent: " << (m_totalTalentPointsAtLevel - talentPoints) << " / " << m_totalTalentPointsAtLevel);
	}

	uint32 GamePlayerS::GetRequiredProficiencyId(const proto::ItemEntry& itemEntry) const
	{
		if (itemEntry.has_requiredproficiency() && itemEntry.requiredproficiency() > 0)
		{
			return itemEntry.requiredproficiency();
		}

		if (itemEntry.has_subclass())
		{
			const auto* subclass = GetProject().itemSubclasses.getById(itemEntry.subclass());
			if (subclass && subclass->has_requiredproficiency())
			{
				return subclass->requiredproficiency();
			}
		}

		return 0;
	}

	const proto::ItemEntry* GamePlayerS::GetUsableEquippedEntry(const uint8 equipmentSlot) const
	{
		const auto item = m_inventory.GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, equipmentSlot).GetAbsolute());
		if (!item || item->IsBroken())
		{
			return nullptr;
		}

		const proto::ItemEntry& entry = item->GetEntry();
		if (!HasProficiency(GetRequiredProficiencyId(entry)))
		{
			return nullptr;
		}

		return &entry;
	}

	float GamePlayerS::GetMeleeAttackReach() const
	{
		float reach = GetMeleeReach();

		const proto::ItemEntry* mainHand = GetUsableEquippedEntry(player_equipment_slots::Mainhand);
		if (mainHand)
		{
			const auto* subclass = GetProject().itemSubclasses.getById(mainHand->subclass());
			if (subclass)
			{
				reach += subclass->melee_reach_bonus();
			}
		}

		return reach;
	}

	bool GamePlayerS::MeetsWeaponRequirement(const proto::SpellEntry& spell) const
	{
		return mmo::MeetsWeaponRequirement(spell,
			GetUsableEquippedEntry(player_equipment_slots::Mainhand),
			GetUsableEquippedEntry(player_equipment_slots::Offhand));
	}

	void GamePlayerS::RefreshWeaponBoundAuras()
	{
		// Own auras. Collected first: removing or toggling an aura can run callbacks that change m_auras.
		const std::vector<std::shared_ptr<AuraContainer>> ownAuras(m_auras.begin(), m_auras.end());
		for (const auto& aura : ownAuras)
		{
			const proto::SpellEntry& spell = aura->GetSpell();
			if (aura->GetCasterId() != GetGuid() || !HasWeaponRequirement(spell))
			{
				continue;
			}

			const bool meetsRequirement = MeetsWeaponRequirement(spell);
			if ((spell.attributes(0) & spell_attributes::Passive) != 0)
			{
				// Weapon-bound talents stay learned, they only stop working without the weapon.
				if (aura->IsApplied() != meetsRequirement)
				{
					aura->SetApplied(meetsRequirement);
				}
			}
			else if (!meetsRequirement)
			{
				aura->SetApplied(false);
				RemoveAura(aura);
			}
		}

		// Abilities such as Block are no auras, but follow the weapon requirement of their passive all the same.
		for (const auto* spell : m_spells)
		{
			if ((spell->attributes(0) & spell_attributes::Passive) != 0 && HasWeaponRequirement(*spell))
			{
				RefreshAbilityEffects(*spell);
			}
		}

		// This player's weapon-bound auras on other units. Other casters' copies stay untouched.
		const std::vector<std::weak_ptr<GameUnitS>> targets = m_weaponBoundAuraTargets;
		std::vector<std::weak_ptr<GameUnitS>> stillTracked;
		for (const auto& weakTarget : targets)
		{
			const auto target = weakTarget.lock();
			if (!target)
			{
				continue;
			}

			std::vector<uint32> failedSpellIds;
			bool keepsWeaponBoundAura = false;
			target->ForEachAura([this, &failedSpellIds, &keepsWeaponBoundAura](const AuraContainer& aura)
				{
					if (aura.GetCasterId() != GetGuid() || !HasWeaponRequirement(aura.GetSpell()))
					{
						return;
					}

					if (MeetsWeaponRequirement(aura.GetSpell()))
					{
						keepsWeaponBoundAura = true;
					}
					else
					{
						failedSpellIds.push_back(aura.GetSpellId());
					}
				});

			for (const uint32 spellId : failedSpellIds)
			{
				target->RemoveAllAurasFromCaster(GetGuid(), spellId);
			}

			if (keepsWeaponBoundAura)
			{
				stillTracked.push_back(target);
			}
		}

		// Removing auras may have recorded new targets meanwhile (callbacks): keep those as well.
		for (const auto& weakTarget : m_weaponBoundAuraTargets)
		{
			const auto target = weakTarget.lock();
			if (!target)
			{
				continue;
			}

			const bool known = std::any_of(targets.begin(), targets.end(), [&target](const std::weak_ptr<GameUnitS>& other)
				{
					return other.lock() == target;
				});
			if (!known)
			{
				stillTracked.push_back(target);
			}
		}

		m_weaponBoundAuraTargets = std::move(stillTracked);
	}

	void GamePlayerS::SetConfiguration(const AvatarConfiguration &configuration)
	{
		m_configuration = configuration;
		RefreshHeight();
	}

	void GamePlayerS::RefreshHeight()
	{
		if (!m_raceEntry)
		{
			return;
		}

		Set<float>(object_fields::Scale, character_height::GetScale(m_configuration, character_height::GetLimits(*m_raceEntry)));
	}

	void GamePlayerS::SetPlayerWatcher(NetPlayerWatcher *watcher)
	{
		m_netPlayerWatcher = watcher;
	}

	void GamePlayerS::SetClass(const proto::ClassEntry &classEntry)
	{
		m_classEntry = &classEntry;

		Set<int32>(object_fields::MaxLevel, classEntry.levelbasevalues_size());
		Set<int32>(object_fields::PowerType, classEntry.powertype());
		Set<int32>(object_fields::Class, classEntry.id());
		RefreshStats();
	}

	void GamePlayerS::SetRace(const proto::RaceEntry &raceEntry)
	{
		m_raceEntry = &raceEntry;

		Set<uint32>(object_fields::Race, raceEntry.id());
		Set<uint32>(object_fields::FactionTemplate, raceEntry.factiontemplate());
		RefreshHeight();
	}

	void GamePlayerS::SetGender(const uint8 gender)
	{
		uint32 bytes = Get<uint32>(object_fields::Bytes);

		// Clear the first byte (gender) and then set the new gender
		bytes &= 0xffffff00;				  // Clear the first byte (mask with 0s in the gender byte and 1s elsewhere)
		bytes |= static_cast<uint32>(gender); // Set the new gender

		Set<uint32>(object_fields::Bytes, bytes);

		// Update visual
		if (m_raceEntry)
		{
			Set<uint32>(object_fields::DisplayId, gender == 0 ? m_raceEntry->malemodel() : m_raceEntry->femalemodel());
		}
	}

	uint8 GamePlayerS::GetGender() const
	{
		const uint32 bytes = Get<uint32>(object_fields::Bytes);
		return bytes & 0xff; // Return only the first byte (gender)
	}

	void GamePlayerS::SetAttributeCost(const uint32 attribute, const uint8 cost)
	{
		SetAttributeByte(object_fields::AttributePointCost, attribute, cost);
	}

	void GamePlayerS::SetAttributeByte(const uint32 firstField, const uint32 attribute, const uint8 value)
	{
		ASSERT(attribute < MaxAttributes);

		// Four 8-bit values per 32 bit field
		const uint32 field = firstField + attribute / 4;
		const uint32 shift = (attribute % 4) * 8;

		uint32 packed = Get<uint32>(field);
		packed &= ~(static_cast<uint32>(0xFF) << shift); // Clear the 8-bit slot
		packed |= static_cast<uint32>(value) << shift;	 // Set the 8-bit value

		Set<uint32>(field, packed);
	}

	uint8 GamePlayerS::GetAttributeCost(uint32 attribute) const
	{
		ASSERT(attribute < MaxAttributes);

		const uint32 attributeCostPacked = Get<uint32>(object_fields::AttributePointCost + attribute / 4);
		return (attributeCostPacked >> ((attribute % 4) * 8)) & 0xFF;
	}

	void GamePlayerS::ApplyItemStats(const GameItemS &item, const bool apply)
	{
		const auto &itemEntry = item.GetEntry();

		// Weapon-bound auras follow the main and off hand. Checked once the whole inventory operation
		// is done: a swap removes the old weapon before it applies the new one.
		switch (itemEntry.inventorytype())
		{
		case inventory_type::MainHandWeapon:
		case inventory_type::OffHandWeapon:
		case inventory_type::Weapon:
		case inventory_type::TwoHandedWeapon:
		case inventory_type::Shield:
		case inventory_type::Holdable:
			m_weaponRevalidationCountdown.SetEnd(GetAsyncTimeMs());
			break;
		default:
			break;
		}

		// The inventory sets or clears the glider slot field before it applies or removes the
		// item's stats, so the Vigor pool can follow the slot here. The glider's glide stats set the
		// glide settings regardless of durability, as clients (which cannot see it) do the same.
		if (itemEntry.inventorytype() == inventory_type::Glider)
		{
			m_vigor.SetSettings(GetAsyncTimeMs(), apply ? ApplyGlideModifiers(TraversalSettings(), GetGlideModifiers(itemEntry)) : TraversalSettings());
			UpdateMaxVigor();
			if (!apply)
			{
				gliderUnequipped();
			}
		}

		// Check if item requires proficiency
		if (itemEntry.inventorytype() != inventory_type::NonEquip)
		{
			const uint32 requiredProficiencyId = GetRequiredProficiencyId(itemEntry);

			// Do not apply if proficiency check failed
			if (requiredProficiencyId > 0 && !HasProficiency(requiredProficiencyId))
			{
				return;
			}
		}

		if (itemEntry.durability() == 0 || item.Get<uint32>(object_fields::Durability) > 0)
		{
			// Apply values
			for (int i = 0; i < itemEntry.stats_size(); ++i)
			{
				const auto &stat = itemEntry.stats(i);
				if (stat.value() != 0)
				{
					switch (stat.type())
					{
					case item_stat::Mana:
						UpdateModifierValue(unit_mods::Mana, unit_mod_type::TotalValue, stat.value(), apply);
						break;
					case item_stat::Health:
						UpdateModifierValue(unit_mods::Health, unit_mod_type::TotalValue, stat.value(), apply);
						break;
					default:
						{
							const int32 attribute = item_stat::ToAttribute(stat.type());
							if (attribute >= 0 && attribute < static_cast<int32>(MaxAttributes))
							{
								UpdateModifierValue(GetUnitModByStat(static_cast<uint8>(attribute)), unit_mod_type::TotalValue, stat.value(), apply);
							}
						}
						break;
					}
				}
			}

			std::array<bool, 6> shouldUpdateResi;
			shouldUpdateResi.fill(false);

			if (itemEntry.armor())
			{
				UpdateModifierValue(unit_mods::Armor, unit_mod_type::BaseValue, itemEntry.armor(), apply);
			}

			if (itemEntry.block())
			{
				UpdateModifierValue(unit_mods::BlockValue, unit_mod_type::BaseValue, itemEntry.block(), apply);
			}

			if (itemEntry.holyres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceHoly, unit_mod_type::TotalValue, itemEntry.holyres(), apply);
				shouldUpdateResi[0] = true;
			}
			if (itemEntry.fireres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceFire, unit_mod_type::TotalValue, itemEntry.fireres(), apply);
				shouldUpdateResi[1] = true;
			}
			if (itemEntry.natureres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceNature, unit_mod_type::TotalValue, itemEntry.natureres(), apply);
				shouldUpdateResi[2] = true;
			}
			if (itemEntry.frostres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceFrost, unit_mod_type::TotalValue, itemEntry.frostres(), apply);
				shouldUpdateResi[3] = true;
			}
			if (itemEntry.shadowres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceShadow, unit_mod_type::TotalValue, itemEntry.shadowres(), apply);
				shouldUpdateResi[4] = true;
			}
			if (itemEntry.arcaneres() != 0)
			{
				UpdateModifierValue(unit_mods::ResistanceArcane, unit_mod_type::TotalValue, itemEntry.arcaneres(), apply);
				shouldUpdateResi[5] = true;
			}

			if (apply)
			{
				SpellTargetMap targetMap;
				targetMap.SetUnitTarget(GetGuid());
				targetMap.SetTargetMap(spell_cast_target_flags::Self);

				for (auto &spell : item.GetEntry().spells())
				{
					// Trigger == onEquip?
					if (spell.trigger() == item_spell_trigger::OnEquip)
					{
						if (const auto *spellEntry = m_project.spells.getById(spell.spell()))
						{
							CastSpell(targetMap, *spellEntry, 0, true, item.GetGuid());
						}
					}
				}
			}
			else
			{
				RemoveAllAurasDueToItem(item.GetGuid());
			}

			UpdateArmor();
			UpdateDamage();
			UpdateCombatStatFields();
		}
	}

	void GamePlayerS::ResetAttributePoints()
	{
		m_attributePointEnhancements.fill(0);
		m_attributePointsSpent.fill(0);
		RefreshStats();
		RefreshAttributeStages();

		attributePointsReset();
	}

	void GamePlayerS::RefreshAttributeStages()
	{
		// Spells can only be cast in a world: at login the spending is applied before that.
		if (!m_classEntry || !GetWorldInstance())
		{
			return;
		}

		std::vector<uint32> wanted = CollectAttributeStageSpells(m_project.attributes.getTemplates(), *m_classEntry, m_attributePointEnhancements);
		wanted.erase(std::remove_if(wanted.begin(), wanted.end(), [this](const uint32 spellId)
			{
				if (m_project.spells.getById(spellId))
				{
					return false;
				}

				WLOG("Unknown attribute stage spell " << spellId << " skipped for player " << log_hex_digit(GetGuid()));
				return true;
			}), wanted.end());

		// Stored before anything is changed: a nested call finds nothing left to do.
		const std::vector<uint32> previous = std::exchange(m_activeStageSpells, wanted);
		if (previous == wanted)
		{
			return;
		}

		// Settled first: exchanging the auras does it as well, and what it adds then would be overwritten below.
		SettleRegeneration();
		const uint32 health = GetHealth();
		const uint32 mana = Get<uint32>(object_fields::Mana);

		for (const uint32 spellId : previous)
		{
			if (!std::binary_search(wanted.begin(), wanted.end(), spellId))
			{
				RemoveAllAurasFromCaster(GetGuid(), spellId);
			}
		}

		SpellTargetMap target;
		target.SetTargetMap(spell_cast_target_flags::Self);
		for (const uint32 spellId : wanted)
		{
			if (!std::binary_search(previous.begin(), previous.end(), spellId))
			{
				CastSpell(target, *m_project.spells.getById(spellId), 0, true, 0);
			}
		}

		// While a bonus is exchanged the maximum may drop for a moment and cap the current value.
		// Only the final maximum counts.
		Set<uint32>(object_fields::Health, std::min(health, GetMaxHealth()));
		Set<uint32>(object_fields::Mana, std::min(mana, Get<uint32>(object_fields::MaxMana)));
	}

	void GamePlayerS::ActivatePassiveSpells()
	{
		GameUnitS::ActivatePassiveSpells();
		RefreshAttributeStages();
	}

	void GamePlayerS::ResetTalents()
	{
		// Remove all talent spells
		for (int i = 0; i < m_project.talents.count(); ++i)
		{
			const auto &talent = m_project.talents.getTemplates().entry(i);

			// Unlearn all ranks of this talent
			for (int rank = 0; rank < talent.ranks_size(); ++rank)
			{
				RemoveSpell(talent.ranks(rank));
			}
		}

		// Clear talent data
		m_talents.clear();

		// The points come back: without this the character kept none to spend until it next
		// levelled or logged in, and a reset left it with no talents and no way to learn any.
		UpdateTalentPoints();

		// Follow-up ranks of the removed talents are no longer usable (they stay known).
		RefreshTalentGatedSpells();
		RefreshStats();

		talentsReset();
	}

	uint8 GamePlayerS::CalculateAttributeCost(const uint32 pointsSpent)
	{
		const double a = 1.5;  // Initial growth multiplier
		const double b = 2.0;  // Offset for smoothing
		const double c = 0.02; // Exponential growth factor
		const double d = 1.5;  // Exponential growth exponent

		// Calculate cost with both square root and exponential components
		double cost = a * std::sqrt(pointsSpent + b) + c * std::pow(pointsSpent, d);

		// Cap the cost at 255
		return static_cast<uint8>(std::min(cost, 255.0));
	}

	uint8 GamePlayerS::GetBagSlotCount(const bag_slot_kind::Type kind) const noexcept
	{
		return kind == bag_slot_kind::Realm ? GetRealmBagSlotCount() : GetExtraBagSlotCount();
	}

	buy_bag_slot_result::Type GamePlayerS::BuyBagSlot(const bag_slot_kind::Type kind, const uint8 expectedCount)
	{
		if (!IsAlive() || !GetWorldInstance())
		{
			return buy_bag_slot_result::NotNow;
		}

		const uint8 count = GetBagSlotCount(kind);
		if (count != expectedCount)
		{
			return buy_bag_slot_result::OutOfDate;
		}

		const uint32 price = GetBagSlotPrice(kind, count);
		if (price == 0)
		{
			return buy_bag_slot_result::AllBought;
		}

		if (!ConsumeMoney(price))
		{
			return buy_bag_slot_result::NotEnoughMoney;
		}

		UnlockNextBagSlot(kind);
		return buy_bag_slot_result::Ok;
	}

	void GamePlayerS::UnlockNextBagSlot(const bag_slot_kind::Type kind)
	{
		const uint32 field = kind == bag_slot_kind::Realm ? object_fields::RealmBagSlotCount : object_fields::ExtraBagSlotCount;
		Set<uint32>(field, GetBagSlotCount(kind) + 1);
	}

	bool GamePlayerS::SetLootToRealmBags(const bool enabled)
	{
		if (enabled && GetRealmBagSlotCount() == 0)
		{
			return false;
		}

		Set<uint32>(object_fields::LootToRealmBags, enabled ? 1 : 0);
		return true;
	}

	bool GamePlayerS::HasMoney(const uint32 amount) const
	{
		return Get<uint32>(object_fields::Money) >= amount;
	}

	bool GamePlayerS::ConsumeMoney(const uint32 amount)
	{
		if (!HasMoney(amount))
		{
			return false;
		}

		Set<uint32>(object_fields::Money, Get<uint32>(object_fields::Money) - amount);
		return true;
	}

	bool GamePlayerS::CanAddMoney(const uint32 amount) const
	{
		return amount <= std::numeric_limits<uint32>::max() - Get<uint32>(object_fields::Money);
	}

	void GamePlayerS::AddMoney(const uint32 amount)
	{
		// Saturate rather than wrap: an overflowing add used to leave a near-capped player nearly broke.
		const uint32 money = Get<uint32>(object_fields::Money);
		Set<uint32>(object_fields::Money, CanAddMoney(amount) ? money + amount : std::numeric_limits<uint32>::max());
	}

	QuestStatus GamePlayerS::GetQuestStatus(const uint32 quest) const
	{
		// Daily/weekly quests are locked until their next reset boundary has passed.
		if (const auto rit = m_repeatableResets.find(quest); rit != m_repeatableResets.end())
		{
			if (static_cast<GameTime>(::time(nullptr)) < rit->second)
			{
				return quest_status::Rewarded;
			}
			// Reset has passed: fall through and re-evaluate availability below.
		}
		// Shortcut: rewarded (non-repeatable) quests are only stored with their id as we are not interested in anything else
		else if (m_rewardedQuestIds.contains(quest))
		{
			return quest_status::Rewarded;
		}

		// Check if we have a cached quest state
		if (const auto it = m_quests.find(quest); it != m_quests.end())
		{
			if (it->second.status != quest_status::Available &&
				it->second.status != quest_status::Unavailable)
			{
				return it->second.status;
			}
		}

		// We don't have that quest cached, make a lookup
		const auto *entry = GetProject().quests.getById(quest);
		if (!entry)
		{
			WLOG("Could not find quest " << quest);
			return quest_status::Unavailable;
		}

		if (entry->maxlevel() > 0 && GetLevel() > entry->maxlevel())
		{
			return quest_status::Unavailable;
		}

		// TODO: Check skill

		// Race/Class check
		ASSERT(m_raceEntry);
		ASSERT(m_classEntry);

		const uint32 charRaceBit = IdMaskBit(m_raceEntry->id());
		if (entry->requiredraces() && (entry->requiredraces() & charRaceBit) == 0)
		{
			return quest_status::Unavailable;
		}

		if (!IsQuestClassAllowed(*entry))
		{
			return quest_status::Unavailable;
		}

		// Class-unlock chains are only offered while the target class is still locked. This also
		// hides them from characters that started as that class (the initial class is always known).
		if (entry->has_unlocksclass() && IsClassKnown(entry->unlocksclass()))
		{
			return quest_status::Unavailable;
		}

		// Quest chain checks
		if (entry->prevquestid())
		{
			if (GetQuestStatus(entry->prevquestid()) != quest_status::Rewarded)
			{
				return quest_status::Unavailable;
			}
		}

		// Chain gating: nextquestid back-links (locked until a predecessor is rewarded) and
		// positive exclusive groups (mutually exclusive quests). Both use HasRewardedQuest
		// instead of GetQuestStatus to avoid recursing between group members.
		const auto isRewarded = [this](const uint32 questId) { return HasRewardedQuest(questId); };
		const auto isActiveInLog = [this](const uint32 questId)
		{
			const auto oit = m_quests.find(questId);
			return oit != m_quests.end() &&
				(oit->second.status == quest_status::Incomplete ||
				 oit->second.status == quest_status::Complete ||
				 oit->second.status == quest_status::Failed);
		};

		if (IsQuestLockedByBackLinks(GetProject().quests.getTemplates(), quest, isRewarded))
		{
			return quest_status::Unavailable;
		}

		if (IsQuestLockedByExclusiveGroup(GetProject().quests.getTemplates(), *entry, isRewarded, isActiveInLog))
		{
			return quest_status::Unavailable;
		}

		// Check if the quest is available for us
		if (entry->minlevel() > 0 && GetLevel() < entry->minlevel())
		{
			if (GetLevel() == entry->minlevel() - 1)
			{
				return quest_status::AvailableNextLevel;
			}

			return quest_status::Unavailable;
		}

		return quest_status::Available;
	}

	bool GamePlayerS::IsQuestClassAllowed(const proto::QuestEntry& entry) const
	{
		ASSERT(m_classEntry);
		return mmo::IsQuestClassAllowed(entry.requiredclasses(), m_classEntry->id());
	}

	bool GamePlayerS::HasRewardedQuest(const uint32 quest) const
	{
		// Interval-repeatable quests count as rewarded while they are still locked until their
		// next reset boundary.
		if (const auto rit = m_repeatableResets.find(quest); rit != m_repeatableResets.end())
		{
			return static_cast<GameTime>(::time(nullptr)) < rit->second;
		}

		return m_rewardedQuestIds.contains(quest);
	}

	bool GamePlayerS::TryAutoRewardQuest(const uint32 questId)
	{
		const auto* entry = GetProject().quests.getById(questId);
		if (!entry || (entry->flags() & quest_flags::AutoRewarded) == 0)
		{
			return false;
		}

		// Choice rewards need a player decision — such quests fall back to the manual
		// turn-in flow even when flagged as auto-rewarded.
		if (entry->rewarditemschoice_size() > 0)
		{
			WLOG("Quest " << questId << " is flagged AutoRewarded but offers choice rewards - manual turn-in required");
			return false;
		}

		// RewardQuest validates the Complete status itself.
		return RewardQuest(GetGuid(), questId, 0);
	}

	void GamePlayerS::ScheduleAutoRewardCheck(const uint32 questId)
	{
		const auto* entry = GetProject().quests.getById(questId);
		if (!entry || (entry->flags() & quest_flags::AutoRewarded) == 0)
		{
			return;
		}

		auto* world = GetWorldInstance();
		if (!world)
		{
			// Not in a world yet (login-time load) — retried when the player spawns.
			m_pendingAutoRewardChecks.insert(questId);
			return;
		}

		// Deferred so the reward runs outside the credit path that completed the quest (which may
		// still be iterating quest log slots) and after pending status packets have been sent.
		std::weak_ptr weakThis = std::static_pointer_cast<GamePlayerS>(shared_from_this());
		world->GetUniverse().Post([weakThis, questId]()
		{
			if (const auto strongThis = weakThis.lock())
			{
				strongThis->TryAutoRewardQuest(questId);
			}
		});
	}

	bool GamePlayerS::IsQuestObjectRequirementMet(const uint32 questId, const uint32 objectEntryId) const
	{
		const auto it = m_quests.find(questId);
		if (it == m_quests.end())
		{
			return false;
		}

		const auto* questEntry = GetProject().quests.getById(questId);
		if (!questEntry)
		{
			return false;
		}

		uint8 reqIndex = 0;
		for (const auto& req : questEntry->requirements())
		{
			if (req.objectid() == objectEntryId && req.objectcount() > 0)
			{
				// Requirement is met when the player has collected the required count.
				return it->second.creatures[reqIndex] >= static_cast<uint16>(req.objectcount());
			}
			reqIndex++;
		}

		// No matching object requirement found — object is not gating on this quest.
		return false;
	}

	bool GamePlayerS::AcceptQuest(const uint32 quest)
	{
		if (const QuestStatus status = GetQuestStatus(quest); status != quest_status::Available)
		{
			// We can't take that quest, maybe because we already completed it or already have it
			return false;
		}

		const auto *questEntry = GetProject().quests.getById(quest);
		if (!questEntry)
		{
			return false;
		}

		const proto::ItemEntry *srcItem = nullptr;
		if (questEntry->srcitemid())
		{
			if ((srcItem = GetProject().items.getById(questEntry->srcitemid())) == nullptr)
			{
				return false;
			}
		}

		// Find next free quest log
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			auto questLogField = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (questLogField.questId == 0 || questLogField.questId == quest)
			{
				// Grant quest source item if possible
				if (srcItem)
				{
					std::map<uint16, uint16> addedBySlot;
					if (auto result = m_inventory.CreateItems(*srcItem, questEntry->srcitemcount(), &addedBySlot); result != inventory_change_failure::Okay)
					{
						// The quest is offered as long as its status is Available, so the player
						// sees an Accept button that refuses here. Tell them why, the same way
						// RewardQuest reports a turn-in that does not fit.
						if (m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnInventoryError(result);
						}

						return false;
					}

					// Notify the player about this
					for (auto &pair : addedBySlot)
					{
						// itemAdded(pair.first, pair.second, false, false);
					}
				}

				// Take that quest
				auto &data = m_quests[quest];
				data.status = quest_status::Incomplete;

				if (questEntry->srcspell())
				{
					if (const auto *spell = GetProject().spells.getById(questEntry->srcspell()))
					{
						// TODO: Maybe we should make the quest giver cast the spell, if it's a unit
						SpellTargetMap targetMap;
						targetMap.SetTargetMap(spell_cast_target_flags::Self | spell_cast_target_flags::Unit);
						targetMap.SetUnitTarget(GetGuid());
						CastSpell(targetMap, *spell, 0, true);
					}
				}

				// Quest timer: store an absolute deadline (unix seconds) and send the remaining
				// time to the client so it can run a local countdown.
				uint32 remainingSeconds = 0;
				if (questEntry->timelimit() > 0)
				{
					const GameTime now = static_cast<GameTime>(::time(nullptr));
					data.expiration = now + questEntry->timelimit();
					remainingSeconds = questEntry->timelimit();
				}

				// Set quest log
				QuestField field;
				field.questId = quest;
				field.status = quest_status::Incomplete;
				field.questTimer = remainingSeconds;

				// Complete if no requirements
				if (FulfillsQuestRequirements(*questEntry))
				{
					data.status = quest_status::Complete;
					field.status = data.status;
				}

				// Update quest log field value
				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
				if (m_netPlayerWatcher)
					m_netPlayerWatcher->OnQuestDataChanged(quest, data);

				// Start the fail countdown for timed quests.
				if (data.expiration > 0)
				{
					ArmQuestTimer(quest, data.expiration);
				}

				if (data.status == quest_status::Complete)
				{
					ScheduleAutoRewardCheck(quest);
				}

				return true;
			}
		}

		// No free quest slot found
		return false;
	}

	bool GamePlayerS::AbandonQuest(const uint32 quest)
	{
		// Find next free quest log
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			auto questLogField = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (questLogField.questId == quest)
			{
				m_quests.erase(quest);
				CancelQuestTimer(quest);

				// The quest's source item goes with it, as on turn-in. AcceptQuest grants it afresh
				// every time, so abandon and re-accept used to farm unlimited copies.
				if (const auto* questEntry = GetProject().quests.getById(quest); questEntry && questEntry->srcitemid())
				{
					if (const auto* itemEntry = GetProject().items.getById(questEntry->srcitemid()))
					{
						// 0 means: remove ALL of this item
						m_inventory.RemoveItems(*itemEntry, 0);
					}
				}

				// Reset quest log
				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), QuestField());
				if (m_netPlayerWatcher)
					m_netPlayerWatcher->OnQuestDataChanged(quest, QuestStatusData());

				return true;
			}
		}

		return false;
	}

	bool GamePlayerS::CompleteQuest(uint32 quest)
	{
		// Check all quests in the quest log
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId != quest)
			{
				continue;
			}

			// Verify quest state
			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
				continue;

			if (it->second.status != quest_status::Incomplete)
				continue;

			// Find quest
			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
				continue;

			if (!it->second.explored)
			{
				if (quest->flags() & quest_flags::Exploration)
				{
					it->second.explored = true;
				}
			}

			// Counter needed so that the right field is used
			uint8 reqIndex = 0;
			for (const auto &req : quest->requirements())
			{
				if (req.creatureid() != 0)
				{
					// Get current counter
					if (field.counters[reqIndex] < req.creaturecount())
					{
						// Increment and update counter
						field.counters[reqIndex] = req.creaturecount();
						it->second.creatures[reqIndex]++;
					}
				}
				else if (req.objectid() != 0)
				{
					// Get current counter
					if (field.counters[reqIndex] < req.objectcount())
					{
						// Increment and update counter
						field.counters[reqIndex] = req.objectcount();
						it->second.creatures[reqIndex]++;
					}
				}

				reqIndex++;
			}

			// Complete quest
			it->second.status = quest_status::Complete;
			field.status = quest_status::Complete;

			// Save quest progress
			Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
			if (m_netPlayerWatcher)
				m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);

			ScheduleAutoRewardCheck(field.questId);

			return true;
		}

		return false;
	}

	/// @brief Fails the specified quest, updating status and firing fail triggers.
	bool GamePlayerS::FailQuest(uint32 quest)
	{
		// Find the quest in the quest log
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId != quest)
			{
				continue;
			}

			// Verify quest state
			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			// A quest can fail while still in progress or even after its objectives are met but
			// before it has been turned in (e.g. a timed quest that ran out, or death on a
			// "stay alive" quest).
			if (it->second.status != quest_status::Incomplete &&
				it->second.status != quest_status::Complete)
			{
				continue;
			}

			// Set quest status to Failed
			it->second.status = quest_status::Failed;
			field.status = quest_status::Failed;

			// A failed quest no longer has a running timer.
			field.questTimer = 0;
			it->second.expiration = 0;
			CancelQuestTimer(quest);

			// Update quest log field
			Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);

			// Notify client about quest data change
			if (m_netPlayerWatcher)
			{
				m_netPlayerWatcher->OnQuestDataChanged(quest, it->second);
			}

			// Fire fail triggers
			const auto *entry = GetProject().quests.getById(quest);
			if (entry)
			{
				for (const auto triggerId : entry->failtriggers())
				{
					if (const auto *triggerEntry = GetProject().triggers.getById(triggerId))
					{
						unitTrigger(*triggerEntry, *this, this);
					}
				}
			}

			return true;
		}

		return false;
	}

	bool GamePlayerS::RewardQuest(uint64 questgiverGuid, uint32 quest, uint8 rewardChoice)
	{
		// Reward experience
		const auto *entry = m_project.quests.getById(quest);
		if (!entry)
		{
			return false;
		}

		auto it = m_quests.find(quest);
		if (it == m_quests.end())
		{
			return false;
		}
		if (it->second.status != quest_status::Complete)
		{
			return false;
		}

		// A class-gated quest can only be turned in while a matching class is active. The quest
		// stays in the log (frozen) until the player switches back.
		if (!IsQuestClassAllowed(*entry))
		{
			return false;
		}

		// Gather all rewarded items
		std::map<const proto::ItemEntry *, uint16> rewardedItems;
		{
			if (entry->rewarditemschoice_size() > 0)
			{
				// Validate reward index
				if (rewardChoice >= entry->rewarditemschoice_size())
				{
					return false;
				}

				const auto *item = GetProject().items.getById(
					entry->rewarditemschoice(rewardChoice).itemid());
				if (!item)
				{
					return false;
				}

				// Check if the player can store the item
				rewardedItems[item] += entry->rewarditemschoice(rewardChoice).count();
			}
			for (auto &rew : entry->rewarditems())
			{
				const auto *item = GetProject().items.getById(rew.itemid());
				if (!item)
				{
					return false;
				}

				rewardedItems[item] += rew.count();
			}
		}

		// Check whether ALL rewards fit at once. Asking for each entry on its own would let a
		// turn-in that only partially fits start handing out items and then abort half way
		// through, leaving the quest open with part of its rewards already granted.
		{
			std::vector<std::pair<const proto::ItemEntry *, uint16>> itemsToStore;
			itemsToStore.reserve(rewardedItems.size());
			for (auto &pair : rewardedItems)
			{
				itemsToStore.emplace_back(pair.first, pair.second);
			}

			const auto result = m_inventory.CanStoreItems(itemsToStore);
			if (result != inventory_change_failure::Okay)
			{
				if (m_netPlayerWatcher)
				{
					m_netPlayerWatcher->OnInventoryError(result);
				}
				return false;
			}
		}

		// Nothing is taken unless everything is there. The items may be gone although the quest is complete.
		if (!HasRequiredQuestItems(*entry))
		{
			return false;
		}

		// Try to remove all required quest items
		for (const auto &req : entry->requirements())
		{
			if (req.itemid())
			{
				const auto *itemEntry = m_project.items.getById(req.itemid());
				if (!itemEntry)
				{
					return false;
				}

				const auto result = m_inventory.RemoveItems(*itemEntry, req.itemcount());
				if (result != inventory_change_failure::Okay)
				{
					// inventoryChangeFailure(result, nullptr, nullptr);
					return false;
				}
			}
		}

		// Second loop needed to actually create the items
		for (auto &pair : rewardedItems)
		{
			std::map<uint16, uint16> addedBySlot;
			auto result = m_inventory.CreateItems(*pair.first, pair.second, &addedBySlot);
			if (result != inventory_change_failure::Okay)
			{
				// inventoryChangeFailure(result, nullptr, nullptr);
				return false;
			}

			if (m_netPlayerWatcher)
			{
				for (auto &slot : addedBySlot)
				{
					m_netPlayerWatcher->OnItemAdded(slot.first, slot.second, false, false);
				}
			}
		}

		float xpFactor;
		const int32 playerLevel = static_cast<int32>(GetLevel());
		if (playerLevel <= entry->questlevel() + 5)
		{
			xpFactor = 1.0f;
		}
		else if (playerLevel == entry->questlevel() + 6)
		{
			xpFactor = 0.8f;
		}
		else if (playerLevel == entry->questlevel() + 7)
		{
			xpFactor = 0.6f;
		}
		else if (playerLevel == entry->questlevel() + 8)
		{
			xpFactor = 0.4f;
		}
		else if (playerLevel == entry->questlevel() + 9)
		{
			xpFactor = 0.2f;
		}
		else
		{
			xpFactor = 0.1f;
		}

		const uint32 rewardXp = static_cast<uint32>(static_cast<float>(entry->rewardxp()) * xpFactor);
		if (rewardXp > 0)
		{
			RewardExperience(rewardXp);
		}

		// Explicit class XP reward for the active class, scaled by the class level at turn-in
		// relative to the quest's intended level: an under-leveled class is rewarded as if the
		// quest had been designed for its own level, so banking high-level quests cannot
		// power-level a fresh class. Note that the regular rewardxp deliberately does NOT feed
		// class XP (a quest could be completed as one class and banked for another); only this
		// designer-set value does.
		if (entry->rewardclassxp() > 0 && m_classEntry)
		{
			RewardClassExperience(ScaleQuestClassXp(entry->rewardclassxp(), GetActiveClassLevel(), entry->questlevel(), *m_classEntry));
		}

		uint32 money = entry->rewardmoney();
		if (money > 0)
		{
			AddMoney(money);
		}

		// Remove source items of this quest (if any)
		if (entry->srcitemid())
		{
			if (const auto *itemEntry = GetProject().items.getById(entry->srcitemid()))
			{
				// 0 means: remove ALL of this item
				m_inventory.RemoveItems(*itemEntry, 0);
			}
		}

		// Grant reward spell (teach to player)
		if (entry->rewardspell() != 0)
		{
			AddSpell(entry->rewardspell());
		}

		// Unlock reward emote
		if (entry->rewardemote() != 0)
		{
			AddEmote(entry->rewardemote());
		}

		// Cast reward spell on player (if specified separately from learned spell)
		if (entry->rewardspellcast() != 0)
		{
			if (const auto *spellEntry = GetProject().spells.getById(entry->rewardspellcast()))
			{
				SpellTargetMap targetMap;
				targetMap.SetUnitTarget(GetGuid());
				targetMap.SetTargetMap(spell_cast_target_flags::Self);
				CastSpell(targetMap, *spellEntry, 0, true);
			}
		}

		// Fire reward triggers
		for (const auto triggerId : entry->rewardtriggers())
		{
			if (const auto *triggerEntry = GetProject().triggers.getById(triggerId))
			{
				unitTrigger(*triggerEntry, *this, this);
			}
		}

		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			const QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == entry->id())
			{
				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), QuestField());
				break;
			}
		}

		// A rewarded quest no longer has a running timer.
		CancelQuestTimer(quest);

		const uint32 questFlags = entry->flags();
		if (IsIntervalQuest(questFlags))
		{
			// Daily/weekly quests become available again only after the next global reset boundary.
			const GameTime now = static_cast<GameTime>(::time(nullptr));
			const GameTime resetTime = (questFlags & quest_flags::Weekly)
				? GetNextWeeklyResetTime(now)
				: GetNextDailyResetTime(now);

			m_repeatableResets[entry->id()] = resetTime;

			it->second.status = quest_status::Rewarded;
			it->second.expiration = resetTime;
			if (m_netPlayerWatcher)
				m_netPlayerWatcher->OnQuestDataChanged(quest, it->second);
		}
		else if (questFlags & quest_flags::Repeatable)
		{
			// Plain repeatable quests are immediately available again; drop all persisted state.
			it->second.status = quest_status::Available;
			if (m_netPlayerWatcher)
				m_netPlayerWatcher->OnQuestDataChanged(quest, QuestStatusData());
		}
		else
		{
			// Quest was rewarded
			it->second.status = quest_status::Rewarded;
			if (m_netPlayerWatcher)
				m_netPlayerWatcher->OnQuestDataChanged(quest, it->second);

			m_rewardedQuestIds.insert(entry->id());
		}

		m_quests.erase(it);

		if (m_netPlayerWatcher)
			m_netPlayerWatcher->OnQuestCompleted(questgiverGuid, quest, rewardXp, money);

		return true;
	}

	void GamePlayerS::OnQuestKillCredit(const uint64 unitGuid, const proto::UnitEntry &entry)
	{
		const uint32 creditEntry = (entry.killcredit() != 0) ? entry.killcredit() : entry.id();

		// Check all quests in the quest log
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			// Verify quest state
			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			if (it->second.status != quest_status::Incomplete)
			{
				continue;
			}

			// Find quest
			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			// Class-gated quests are frozen while a non-matching class is active: no progress.
			if (!IsQuestClassAllowed(*quest))
			{
				continue;
			}

			// Counter needed so that the right field is used
			uint8 reqIndex = 0;
			for (const auto &req : quest->requirements())
			{
				if (req.creatureid() == creditEntry)
				{
					// Get current counter
					uint8 counter = field.counters[reqIndex];
					if (counter < req.creaturecount())
					{
						// Increment and update counter
						field.counters[reqIndex] = ++counter;
						it->second.creatures[reqIndex]++;

						// Fire signal to update UI
						if (m_netPlayerWatcher)
							m_netPlayerWatcher->OnQuestKillCredit(*quest, unitGuid, creditEntry, it->second.creatures[reqIndex], req.creaturecount());

						// Check if this completed the quest
						if (FulfillsQuestRequirements(*quest))
						{
							// Complete quest
							it->second.status = quest_status::Complete;
							field.status = quest_status::Complete;
							ScheduleAutoRewardCheck(field.questId);
						}

						// Save quest progress
						Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
						if (m_netPlayerWatcher)
							m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
					}

					// Continue with next quest, as multiple quests could require the same
					// creature kill credit
					continue;
				}

				reqIndex++;
			}
		}
	}

	bool GamePlayerS::FulfillsQuestRequirements(const proto::QuestEntry &entry) const
	{
		// Check if the character has this quest entry
		auto it = m_quests.find(entry.id());
		if (it == m_quests.end())
		{
			return false;
		}

		// Exploration quests need their exploration/event credit even when they have no
		// counter-based requirements at all, so this must be checked before the
		// requirement-count shortcut below.
		if (entry.flags() & quest_flags::Exploration)
		{
			if (!it->second.explored)
			{
				return false;
			}
		}

		// Now check for quest requirements
		if (entry.requirements_size() == 0)
		{
			return true;
		}

		// Now check all available quest requirements
		uint32 counter = 0;
		for (const auto &req : entry.requirements())
		{
			// Creature kill / spell cast required
			if (req.creatureid() != 0)
			{
				if (it->second.creatures[counter] < req.creaturecount())
				{
					return false;
				}
			}

			// Object interaction / spell cast on object required
			if (req.objectid() != 0)
			{
				if (it->second.creatures[counter] < req.objectcount())
				{
					return false;
				}
			}

			// Increase counter
			counter++;
		}

		return HasRequiredQuestItems(entry);
	}

	bool GamePlayerS::HasRequiredQuestItems(const proto::QuestEntry &entry) const
	{
		std::map<uint32, uint32> requiredItems;
		for (const auto &req : entry.requirements())
		{
			if (req.itemid() != 0)
			{
				requiredItems[req.itemid()] += req.itemcount();
			}
		}

		return std::all_of(requiredItems.begin(), requiredItems.end(), [this](const auto &required)
		{
			return m_inventory.GetItemCount(required.first) >= required.second;
		});
	}

	void GamePlayerS::RevalidateItemQuests()
	{
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			const auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			const auto &requirements = quest->requirements();
			if (std::none_of(requirements.begin(), requirements.end(), [](const auto &req) { return req.itemid() != 0 || req.sourceid() != 0; }))
			{
				continue;
			}

			QuestStatus newStatus = it->second.status;
			if (it->second.status == quest_status::Complete)
			{
				// Only missing items open a finished quest again. Kills cannot get lost, and a script may have
				// finished the quest without all of them being counted.
				if (!HasRequiredQuestItems(*quest))
				{
					newStatus = quest_status::Incomplete;
				}
			}
			else if (it->second.status == quest_status::Incomplete)
			{
				// Class-gated quests are frozen while a non-matching class is active: no progress.
				if (IsQuestClassAllowed(*quest) && FulfillsQuestRequirements(*quest))
				{
					newStatus = quest_status::Complete;
				}
			}

			if (newStatus == it->second.status)
			{
				continue;
			}

			it->second.status = newStatus;
			field.status = newStatus;
			Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
			if (m_netPlayerWatcher)
			{
				m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
			}

			if (newStatus == quest_status::Complete)
			{
				ScheduleAutoRewardCheck(field.questId);
			}
		}
	}

	bool GamePlayerS::IsQuestlogFull() const
	{
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			// If this quest log slot is empty, we can stop as there is at least one
			// free quest slot available
			if (Get<uint32>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32))) == 0)
			{
				return false;
			}
		}

		// No free quest slots found
		return true;
	}

	void GamePlayerS::OnQuestExploration(uint32 questId)
	{
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId != questId)
			{
				continue;
			}

			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				return;
			}

			if (it->second.status != quest_status::Incomplete || it->second.explored)
			{
				return;
			}

			const auto* quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				return;
			}

			it->second.explored = true;

			if (FulfillsQuestRequirements(*quest))
			{
				it->second.status = quest_status::Complete;
				field.status = quest_status::Complete;
				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
				ScheduleAutoRewardCheck(field.questId);
			}

			if (m_netPlayerWatcher)
			{
				m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
			}

			return;
		}
	}

	void GamePlayerS::OnQuestObjectUseCredit(const uint64 objectGuid, const uint32 objectEntryId)
	{
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			if (it->second.status != quest_status::Incomplete)
			{
				continue;
			}

			const auto* quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			// Class-gated quests are frozen while a non-matching class is active: no progress.
			if (!IsQuestClassAllowed(*quest))
			{
				continue;
			}

			uint8 reqIndex = 0;
			for (const auto& req : quest->requirements())
			{
				// Only four packed counter bytes exist per quest log slot; ignore excess rows.
				if (reqIndex >= 4)
				{
					break;
				}

				// Object requirements with a spellcast id are only credited through the
				// spell-cast-on-object path (OnQuestSpellCastCredit).
				if (req.objectid() == objectEntryId && req.objectcount() > 0 && req.spellcast() == 0)
				{
					uint8 counter = field.counters[reqIndex];
					if (counter < req.objectcount())
					{
						field.counters[reqIndex] = ++counter;
						it->second.creatures[reqIndex]++;

						Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);

						if (m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnQuestKillCredit(*quest, objectGuid, objectEntryId, counter, req.objectcount());
						}

						// If this was the last use needed for this specific object requirement,
						// tell the player watcher so it can refresh nearby object interactability.
						if (counter >= req.objectcount() && m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnQuestObjectRequirementMet(field.questId);
						}

						if (FulfillsQuestRequirements(*quest))
						{
							it->second.status = quest_status::Complete;
							field.status = quest_status::Complete;
							Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
							ScheduleAutoRewardCheck(field.questId);
						}

						if (m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
						}
					}
				}

				reqIndex++;
			}
		}
	}

	void GamePlayerS::OnQuestItemAddedCredit(const proto::ItemEntry &entry, uint32 amount)
	{
		const uint32 currentTotal = m_inventory.GetItemCount(entry.id());
		const uint32 previousTotal = (currentTotal >= amount) ? (currentTotal - amount) : 0;

		// If this is set to true, all nearby objects will be updated
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			// Check if the player really has accepted that quest
			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			// Check if the quest was already completed
			if (it->second.status != quest_status::Incomplete)
			{
				continue;
			}

			// Get quest template entry
			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			// Class-gated quests are frozen while a non-matching class is active: no progress.
			if (!IsQuestClassAllowed(*quest))
			{
				continue;
			}

			// If this is set to true, all requirements of this quest will be reevaluated, which costs
			// some time. So this variable is only updated, if a quest requirement status changed between
			// Completed and Uncomplete to save performance.
			bool validateQuest = false;

			// Check every quest entry requirement
			for (const auto &req : quest->requirements())
			{
				uint32 requiredCount = 0;
				if (req.itemid() == entry.id())
				{
					requiredCount = req.itemcount();
				}
				else if (req.sourceid() == entry.id())
				{
					requiredCount = req.sourcecount();
				}
				else
				{
					continue;
				}

				const uint32 previousCount = std::min(previousTotal, requiredCount);
				const uint32 currentCount = std::min(currentTotal, requiredCount);

				if (currentCount > previousCount && m_netPlayerWatcher)
				{
					m_netPlayerWatcher->OnQuestItemCredit(*quest, entry.id(), currentCount, requiredCount);
				}

				// Individual item requirement satisfied — refresh object interactability even
				// if the overall quest is not yet complete (other objectives may remain open).
				if (currentCount >= requiredCount && m_netPlayerWatcher)
				{
					m_netPlayerWatcher->OnQuestObjectRequirementMet(field.questId);
				}

				if (currentCount >= requiredCount)
				{
					validateQuest = true;
				}
			}

			// Check if the quest requirements need to be reevaluated
			if (validateQuest)
			{
				// Quest is fulfilled now
				if (FulfillsQuestRequirements(*quest))
				{
					it->second.status = quest_status::Complete;
					field.status = quest_status::Complete;
					if (m_netPlayerWatcher)
						m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);

					ScheduleAutoRewardCheck(field.questId);
				}

				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
			}
		}
	}

	void GamePlayerS::OnQuestItemRemovedCredit(const proto::ItemEntry &entry, uint32 amount)
	{
		// If this is set to true, all nearby objects will be updated
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			// Check if the player really has accepted that quest
			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			// Only check quests that are currently complete - item removal might make them incomplete
			if (it->second.status != quest_status::Complete)
			{
				continue;
			}

			// Get quest template entry
			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			// If this is set to true, all requirements of this quest will be reevaluated, which costs
			// some time. So this variable is only updated, if a quest requirement status changed between
			// Completed and Uncomplete to save performance.
			bool validateQuest = false;

			// Check every quest entry requirement
			for (const auto &req : quest->requirements())
			{
				if (req.itemid() == entry.id())
				{
					if (!HasRequiredQuestItems(*quest))
					{
						validateQuest = true;
					}
				}
				else if (req.sourceid() == entry.id())
				{
					if (m_inventory.GetItemCount(entry.id()) < req.sourcecount())
					{
						validateQuest = true;
					}
				}
			}

			// Check if the quest requirements need to be reevaluated
			if (validateQuest)
			{
				// Quest is fulfilled now
				if (!FulfillsQuestRequirements(*quest))
				{
					it->second.status = quest_status::Incomplete;
					field.status = quest_status::Incomplete;
					if (m_netPlayerWatcher)
						m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
				}

				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
			}
		}
	}

	void GamePlayerS::OnQuestSpellCastCredit(uint32 spellId, GameObjectS &target)
	{
		const uint32 targetEntry = target.Get<uint32>(object_fields::Entry);

		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			auto it = m_quests.find(field.questId);
			if (it == m_quests.end())
			{
				continue;
			}

			if (it->second.status != quest_status::Incomplete)
			{
				continue;
			}

			const auto *quest = GetProject().quests.getById(field.questId);
			if (!quest)
			{
				continue;
			}

			// Class-gated quests are frozen while a non-matching class is active: no progress.
			if (!IsQuestClassAllowed(*quest))
			{
				continue;
			}

			uint8 reqIndex = 0;
			for (const auto &req : quest->requirements())
			{
				if (req.spellcast() == spellId && req.objectid() == targetEntry)
				{
					uint8 counter = field.counters[reqIndex];
					if (counter < req.objectcount())
					{
						field.counters[reqIndex] = ++counter;
						it->second.creatures[reqIndex]++;

						Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);

						if (m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnQuestKillCredit(*quest, target.GetGuid(), targetEntry, counter, req.objectcount());
						}

						// If this was the last use needed for this specific object requirement,
						// tell the player watcher so it can refresh nearby object interactability.
						if (counter >= req.objectcount() && m_netPlayerWatcher)
						{
							m_netPlayerWatcher->OnQuestObjectRequirementMet(field.questId);
						}

						if (FulfillsQuestRequirements(*quest))
						{
							it->second.status = quest_status::Complete;
							field.status = quest_status::Complete;
							Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field);
							if (m_netPlayerWatcher)
							{
								m_netPlayerWatcher->OnQuestDataChanged(field.questId, it->second);
							}

							ScheduleAutoRewardCheck(field.questId);
						}
					}
				}

				reqIndex++;
			}
		}
	}

	bool GamePlayerS::NeedsQuestItem(uint32 itemId) const
	{
		// TODO

		return false;
	}

	float GamePlayerS::GetUnitMissChance() const
	{
		return GameUnitS::GetUnitMissChance();
	}

	const proto::SpellEntry* GamePlayerS::GetAutoAttackSpell(WeaponAttack attackType) const
	{
		if (!m_classEntry)
		{
			return nullptr;
		}

		if (attackType == weapon_attack::OffhandAttack)
		{
			// Prefer a dedicated off-hand auto-attack spell, otherwise reuse the main-hand spell.
			// The off-hand weapon's damage and the off-hand damage multiplier are applied by the
			// weapon-damage effect based on the current swing hand.
			if (m_classEntry->has_offhand_auto_attack_spell() && m_classEntry->offhand_auto_attack_spell() != 0)
			{
				return m_project.spells.getById(m_classEntry->offhand_auto_attack_spell());
			}
		}

		if (m_classEntry->has_mainhand_auto_attack_spell() && m_classEntry->mainhand_auto_attack_spell() != 0)
		{
			return m_project.spells.getById(m_classEntry->mainhand_auto_attack_spell());
		}

		return nullptr;
	}

	void GamePlayerS::GetAutoAttackDamageRange(WeaponAttack attackType, float& outMin, float& outMax) const
	{
		if (attackType != weapon_attack::OffhandAttack)
		{
			GameUnitS::GetAutoAttackDamageRange(attackType, outMin, outMax);
			return;
		}

		// Off-hand: source the damage range from the equipped off-hand weapon and add attack-power
		// scaling, mirroring UpdateDamage() but using the off-hand weapon's own swing time. The
		// configurable off-hand damage multiplier is applied by the caller, not here.
		float minDamage = 1.0f;
		float maxDamage = 2.0f;
		uint32 attackSpeed = 2000;

		std::shared_ptr<GameItemS> offHandWeapon = m_inventory.GetWeaponByAttackType(weapon_attack::OffhandAttack, true, true);
		if (offHandWeapon != nullptr)
		{
			if (offHandWeapon->GetEntry().has_damage())
			{
				minDamage = offHandWeapon->GetEntry().damage().mindmg();
				maxDamage = offHandWeapon->GetEntry().damage().maxdmg();
			}

			attackSpeed = offHandWeapon->GetEntry().delay();
			if (attackSpeed == 0)
			{
				attackSpeed = 2000;
			}
		}

		const float attackPower = Get<float>(object_fields::AttackPower);
		const float attackTime = static_cast<float>(attackSpeed) / 1000.0f;
		const float baseValue = attackPower / 14.0f * attackTime;

		outMin = baseValue + minDamage;
		outMax = baseValue + maxDamage;
	}

	uint32 GamePlayerS::GetBaseAutoAttackTime(WeaponAttack attackType) const
	{
		if (attackType == weapon_attack::OffhandAttack)
		{
			std::shared_ptr<GameItemS> offHandWeapon = m_inventory.GetWeaponByAttackType(weapon_attack::OffhandAttack, true, true);
			if (offHandWeapon != nullptr)
			{
				const uint32 delay = offHandWeapon->GetEntry().delay();
				if (delay > 0)
				{
					return delay;
				}
			}
		}

		return GameUnitS::GetBaseAutoAttackTime(attackType);
	}

	bool GamePlayerS::HasUsableOffhandWeapon() const
	{
		return m_inventory.GetWeaponByAttackType(weapon_attack::OffhandAttack, true, true) != nullptr;
	}

	void GamePlayerS::NotifyQuestRewarded(const uint32 questId)
	{
		ASSERT(!m_rewardedQuestIds.contains(questId));

		// Add to the list of completed quest ids
		m_rewardedQuestIds.insert(questId);

		// Remove from quest log
		if (auto it = m_quests.find(questId); it != m_quests.end())
		{
			it = m_quests.erase(it);
		}

		// Persist in database
		QuestStatusData completed;
		completed.status = quest_status::Rewarded;
		if (m_netPlayerWatcher)
			m_netPlayerWatcher->OnQuestDataChanged(questId, completed);
	}

	void GamePlayerS::NotifyRepeatableQuestReset(const uint32 questId, const GameTime resetTime)
	{
		m_repeatableResets[questId] = resetTime;
	}

	void GamePlayerS::ArmQuestTimer(const uint32 questId, const GameTime expirationUnix)
	{
		// Drop any previous timer for this quest.
		CancelQuestTimer(questId);

		const GameTime now = static_cast<GameTime>(::time(nullptr));
		if (expirationUnix <= now)
		{
			// Deadline already passed (e.g. it expired while the player was offline).
			FailQuest(questId);
			return;
		}

		const GameTime remainingMs = (expirationUnix - now) * 1000;

		QuestTimer timer;
		timer.countdown = std::make_unique<Countdown>(GetTimers());
		timer.onExpired = timer.countdown->ended.connect([this, questId]()
		{
			FailQuest(questId);
		});
		timer.countdown->SetEnd(GetAsyncTimeMs() + remainingMs);

		m_questTimers[questId] = std::move(timer);
	}

	void GamePlayerS::CancelQuestTimer(const uint32 questId)
	{
		if (const auto it = m_questTimers.find(questId); it != m_questTimers.end())
		{
			if (it->second.countdown)
			{
				it->second.countdown->Cancel();
			}
			m_questTimers.erase(it);
		}
	}

	void GamePlayerS::InitializeQuestTimers()
	{
		for (const auto &[questId, data] : m_quests)
		{
			if (data.expiration == 0)
			{
				continue;
			}

			if (data.status != quest_status::Incomplete &&
				data.status != quest_status::Complete)
			{
				continue;
			}

			// ArmQuestTimer fails the quest immediately if the deadline already passed.
			ArmQuestTimer(questId, data.expiration);
		}

		// Retry auto-rewards for quests that completed but could not be rewarded before the
		// player logged out (e.g. full bags at completion time, or a crash between completion
		// and the deferred reward).
		for (const auto &[questId, data] : m_quests)
		{
			if (data.status == quest_status::Complete)
			{
				ScheduleAutoRewardCheck(questId);
			}
		}
	}

	void GamePlayerS::FailQuestsOnDeath()
	{
		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			const QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0)
			{
				continue;
			}

			const auto *entry = GetProject().quests.getById(field.questId);
			if (!entry)
			{
				continue;
			}

			if ((entry->flags() & quest_flags::StayAlive) != 0)
			{
				FailQuest(field.questId);
			}
		}
	}

	void GamePlayerS::OnKilled(GameUnitS *killer)
	{
		// The persistent pet is dismissed alive and comes back when its owner is resurrected.
		DismissPersistentPet(true);

		GameUnitS::OnKilled(killer);

		// The dead do not breathe
		SetBreathState(m_breath.IsSubmerged());

		// Quests that require the player to stay alive fail upon death.
		FailQuestsOnDeath();
	}

	void GamePlayerS::SetQuestData(uint32 questId, const QuestStatusData &data)
	{
		m_quests[questId] = data;

		for (uint8 i = 0; i < MaxQuestLogSize; ++i)
		{
			QuestField field = Get<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)));
			if (field.questId == 0 || field.questId == questId)
			{
				field.questId = questId;
				field.status = data.status;
				// Send the remaining time (seconds) rather than the absolute deadline so the client
				// can run a local countdown.
				const GameTime now = static_cast<GameTime>(::time(nullptr));
				field.questTimer = (data.expiration > now) ? static_cast<uint32>(data.expiration - now) : 0;
				for (uint8 j = 0; j < 4; ++j)
				{
					field.counters[j] = data.creatures[j];
				}
				Set<QuestField>(object_fields::QuestLogSlot_1 + i * (sizeof(QuestField) / sizeof(uint32)), field, false);
				break;
			}
		}
	}

	bool GamePlayerS::LearnTalent(uint32 talentId, uint32 rank, bool enforceRequirements)
	{
		const auto *talentEntry = m_project.talents.getById(talentId);
		if (!talentEntry)
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn non existing talent " << talentId);
			return false;
		}

		// Check if we may even learn this talent at all
		const auto *talentTab = m_project.talentTabs.getById(talentEntry->tab());
		if (!talentTab)
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " but it refers to non existing tab " << talentEntry->tab());
			return false;
		}

		if (!m_classEntry || talentTab->class_id() != m_classEntry->id())
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " which is not intended for his class!");
			return false;
		}

		// Placeholder talents only show a planned design in the tree; they have no working spell yet.
		if (talentEntry->placeholder())
		{
			WLOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn placeholder talent " << talentId);
			return false;
		}

		// Get current rank. Note that GetTalentRank() returns 0 both when the talent is
		// not learned at all AND when it is learned at rank 0, so we use HasTalent() to
		// disambiguate and treat an unlearned talent as rank -1.
		const bool hasTalent = HasTalent(talentId);
		const int32 currentRank = hasTalent ? static_cast<int32>(GetTalentRank(talentId)) : -1;
		if (currentRank >= static_cast<int32>(talentEntry->ranks_size()) - 1)
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " rank " << rank << " but it is already at max rank!");
			return false; // Already at max rank
		}
		// The rank must reference a valid spell index and must move the talent forward. We deliberately
		// allow jumping straight to a higher rank (the point cost below scales with the difference), which
		// is required when restoring saved talents on login (they are applied directly at their final rank).
		if (rank >= static_cast<uint32>(talentEntry->ranks_size()))
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " at invalid rank " << rank);
			return false;
		}
		if (static_cast<int32>(rank) <= currentRank)
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " at rank " << rank << " which is not higher than the current rank " << currentRank);
			return false;
		}

		// Always need at least one talent point for higher ranks
		const uint32 talentPointCost = hasTalent ? (rank - static_cast<uint32>(currentRank)) : rank + 1;

		// Check if player has enough talent points
		uint32 availablePoints = GetAvailableTalentPoints();
		if (availablePoints < talentPointCost)
		{
			ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " rank " << rank << " but has not enough talent points!");
			return false; // Not enough points
		}

		// Prerequisite and required-points gates are gameplay rules. When restoring already-validated saved
		// talents on login we skip them (the order in which saved talents are applied is not guaranteed to
		// respect prerequisites, and the data was valid when it was saved).
		if (enforceRequirements)
		{
			for (const auto& prerequisite : talentEntry->prerequisites())
			{
				const auto* prerequisiteTalent = m_project.talents.getById(prerequisite.talent_id());
				if (!prerequisiteTalent || prerequisiteTalent->tab() != talentEntry->tab())
				{
					ELOG("Talent " << talentId << " has invalid prerequisite " << prerequisite.talent_id());
					return false;
				}

				const auto learned = m_talents.find(prerequisite.talent_id());
				const uint32 learnedRank = learned == m_talents.end() ? 0 : learned->second + 1;
				if (learnedRank < prerequisite.rank())
				{
					ELOG("Player '" << log_hex_digit(GetGuid()) << "' has not met prerequisite " << prerequisite.talent_id() << " for talent " << talentId);
					return false;
				}
			}
		}

		const uint32 requiredPointsInTab = talentEntry->has_required_points()
			? talentEntry->required_points()
			: talentEntry->row() * 5;
		if (enforceRequirements && requiredPointsInTab > 0)
		{
			uint32 pointsSpentInTab = 0;

			// Count points spent in this talent tab
			for (const auto &[learnedTalentId, learnedRank] : m_talents)
			{
				const auto *learnedTalentEntry = m_project.talents.getById(learnedTalentId);
				if (learnedTalentEntry && learnedTalentEntry->tab() == talentEntry->tab())
				{
					pointsSpentInTab += (learnedRank + 1); // Rank 0 costs 1 point, rank 1 costs 2 points total, etc.
				}
			}

			if (pointsSpentInTab < requiredPointsInTab)
			{
				ELOG("Player '" << log_hex_digit(GetGuid()) << "' tried to learn talent " << talentId << " but only has " << pointsSpentInTab << " points spent in tab (required: " << requiredPointsInTab << ")!");
				return false;
			}
		}

		// Unlearn previous rank's spell if needed
		if (rank > 0)
		{
			RemoveSpell(talentEntry->ranks(rank - 1));

			// TODO: Maybe we should remove all previous spell ranks just to be 100% sure
		}

		// Learn the spell for this rank
		uint32 spellId = talentEntry->ranks(rank);
		AddSpell(spellId);

		// Update talent data
		m_talents[talentId] = rank;

		// Update available points
		UpdateTalentPoints();

		// Follow-up ranks bought earlier become usable again.
		RefreshTalentGatedSpells();

		return true;
	}

	uint32 GamePlayerS::GetTalentRank(const uint32 talentId) const
	{
		const auto it = m_talents.find(talentId);
		if (it == m_talents.end())
		{
			return 0;
		}

		return it->second;
	}

	uint32 GamePlayerS::GetTalentPointsSpent() const
	{
		// TODO: Maybe we should cache this value
		uint32 pointsSpent = 0;

		for (const auto &it : m_talents)
		{
			// Remember: First rank is 0, but it still costs 1 Talent Point to learn this rank
			pointsSpent += (it.second + 1);
		}

		return pointsSpent;
	}

	uint32 GamePlayerS::GetAvailableTalentPoints() const
	{
		// TODO: Should we really use the field map directly here? We own it, so it should be okay but it feels kinda wrong
		return Get<uint32>(object_fields::TalentPoints);
	}

	bool GamePlayerS::HasTalent(uint32 talentId, uint32 rank) const
	{
		// Do we know the talent at all?
		const auto it = m_talents.find(talentId);
		if (it == m_talents.end())
		{
			return false;
		}

		// Do we have at least the specified rank?
		if (it->second < rank)
		{
			// No, we have the talent but a lower rank
			return false;
		}

		// Yes, we have AT LEAST the searched rank
		return true;
	}

	bool GamePlayerS::AddAttributePoint(const uint32 attribute)
	{
		if (!SpendAttributePoint(attribute))
		{
			return false;
		}

		RefreshAttributeStages();
		return true;
	}

	bool GamePlayerS::SpendAttributePoint(const uint32 attribute)
	{
		// Only attributes defined by the game data can receive points
		if (attribute >= MaxAttributes || !m_project.attributes.getById(attribute))
		{
			return false;
		}

		// First determine attribute point cost
		const uint8 cost = CalculateAttributeCost(m_attributePointEnhancements[attribute]);

		// Determine available attribute points
		const uint32 attributePoints = Get<uint32>(object_fields::AvailableAttributePoints);
		if (cost > attributePoints)
		{
			return false;
		}

		// Add point spent
		m_attributePointEnhancements[attribute]++;
		m_attributePointsSpent[attribute] += cost;
		RefreshStats();

		return true;
	}

	void GamePlayerS::RewardExperience(const uint32 xp)
	{
		if (xp == 0)
		{
			return;
		}

		// At max level we can't gain anymore xp
		if (GetLevel() >= GetMaxLevel())
		{
			return;
		}

		Set<uint32>(object_fields::Xp, Get<uint32>(object_fields::Xp) + xp);

		// Levelup as often as required
		while (GetLevel() < GetMaxLevel() && Get<uint32>(object_fields::Xp) >= Get<uint32>(object_fields::NextLevelXp))
		{
			const auto &levelStats = m_classEntry->levelbasevalues(GetLevel() - 1);
			const auto &nextLevelStats = m_classEntry->levelbasevalues(GetLevel());

			// The base values may even fall while the maximums rise with the attributes, so the
			// notification compares the maximums themselves.
			const int32 previousMaxHealth = static_cast<int32>(GetMaxHealth());
			const int32 previousMaxMana = static_cast<int32>(Get<uint32>(object_fields::MaxMana));

			uint32 remainingXp = Get<uint32>(object_fields::Xp) - GetNextLevelXp();
			SetLevel(GetLevel() + 1);

			// A single grant can overshoot the last level up; cap the leftover below the next-level requirement.
			if (GetLevel() >= GetMaxLevel())
			{
				remainingXp = std::min(remainingXp, Get<uint32>(object_fields::NextLevelXp) - 1);
			}
			Set<uint32>(object_fields::Xp, remainingXp);

			// Notified after the level and the experience have changed: the watcher saves the character.
			if (m_netUnitWatcher)
			{
				// Once a class-level curve is configured, talent points come from class levels
				// only (see UpdateTotalTalentPoints), so a character level grants none and the
				// notification must not claim otherwise. The levelbasevalues talentPoints are
				// still the source for legacy classes without such a curve.
				const int32 talentPointsGained = m_classEntry->classlevels_size() > 0 ?
					0 : static_cast<int32>(nextLevelStats.talentpoints());

				std::array<int32, MaxAttributes> attributeDiffs{};
				for (uint32 attribute = 0; attribute < MaxAttributes; ++attribute)
				{
					const int32 current = attribute < static_cast<uint32>(levelStats.attributes_size()) ? static_cast<int32>(levelStats.attributes(attribute)) : 0;
					const int32 next = attribute < static_cast<uint32>(nextLevelStats.attributes_size()) ? static_cast<int32>(nextLevelStats.attributes(attribute)) : 0;
					attributeDiffs[attribute] = next - current;
				}

				m_netUnitWatcher->OnLevelUp(GetLevel(),
											static_cast<int32>(GetMaxHealth()) - previousMaxHealth,
											static_cast<int32>(Get<uint32>(object_fields::MaxMana)) - previousMaxMana,
											attributeDiffs,
											talentPointsGained,
											nextLevelStats.attributepoints());
			}

			// Raised here rather than inside SetLevel: SetLevel is also how a character's stored
			// level is restored when it enters the world, and firing there would replay the
			// level-up effects on every login. Raised after SetLevel so a trigger reads the
			// post-level-up state.
			RaiseTrigger(trigger_event::OnPlayerLevelUp, { GetLevel() }, this);
		}

		// Send packet
		if (m_netUnitWatcher)
		{
			m_netUnitWatcher->OnXpLog(xp);
		}
	}

	void GamePlayerS::RewardClassExperience(const uint32 xp)
	{
		if (xp == 0 || !m_classEntry)
		{
			return;
		}

		// Without a class-level curve the class does not level: don't even accumulate XP so the
		// legacy frozen-at-1 behavior stays fully intact for unconfigured classes.
		if (m_classEntry->classlevels_size() == 0)
		{
			return;
		}

		const uint32 maxClassLevel = std::min<uint32>(m_classEntry->classlevels_size(), 255);

		CharacterClassData& classData = GetOrCreateKnownClass(m_classEntry->id());
		if (classData.classLevel >= maxClassLevel)
		{
			return;
		}

		classData.classXp += xp;

		bool leveledUp = false;
		uint32 talentPointsGained = 0;
		while (classData.classLevel < maxClassLevel &&
			classData.classXp >= m_classEntry->classlevels(classData.classLevel - 1).xptonextlevel())
		{
			classData.classXp -= m_classEntry->classlevels(classData.classLevel - 1).xptonextlevel();
			classData.classLevel++;
			leveledUp = true;

			// Talent points are granted AT the new class level, so they are read from the entry
			// the class just reached. A single grant can cross several ranks: sum them all up.
			talentPointsGained += m_classEntry->classlevels(classData.classLevel - 1).talentpoints();
		}

		// At the class cap there is no next level to progress towards: clear the remainder so the
		// client renders a clean capped state instead of a partially filled bar.
		if (classData.classLevel >= maxClassLevel)
		{
			classData.classXp = 0;
		}

		if (leveledUp)
		{
			// Recomputes the talent point budget from the new class level (UpdateTotalTalentPoints).
			RefreshStats();

			// A pet following the class level grows with it.
			RefreshPersistentPetLevel();
		}

		if (m_netPlayerWatcher)
		{
			const uint32 xpToNextLevel = classData.classLevel < maxClassLevel ?
				m_classEntry->classlevels(classData.classLevel - 1).xptonextlevel() : 0;
			m_netPlayerWatcher->OnClassXpGained(m_classEntry->id(), xp, classData.classLevel, classData.classXp, xpToNextLevel, leveledUp, talentPointsGained);
		}
	}

	void GamePlayerS::RefreshStats()
	{
		ASSERT(m_classEntry);

		GameUnitS::RefreshStats();

		const int32 level = Get<int32>(object_fields::Level);
		ASSERT(level > 0);
		ASSERT(level <= m_classEntry->levelbasevalues_size());

		// Recompute the point budgets: attribute total from character level (character-wide), talent
		// total from the active class's class level.
		UpdateTotalAttributePoints();
		UpdateTotalTalentPoints();

		// Adjust stats
		UpdateAttributePoints();
		UpdateTalentPoints();

		const auto *levelStats = &m_classEntry->levelbasevalues(level - 1);
		for (uint8 attribute = 0; attribute < MaxAttributes; ++attribute)
		{
			const uint32 baseValue = attribute < levelStats->attributes_size() ? levelStats->attributes(attribute) : 0;
			SetModifierValue(GetUnitModByStat(attribute), unit_mod_type::BaseValue, baseValue + m_attributePointEnhancements[attribute]);
		}

		// Update all stats
		for (uint8 attribute = 0; attribute < MaxAttributes; ++attribute)
		{
			UpdateStat(attribute);
		}

		UpdateArmor();

		// The attribute part of spell damage and healing is the base value of these modifiers:
		// rebuilt on every refresh, while auras add to the total value on top.
		SetModifierValue(unit_mods::SpellDamage, unit_mod_type::BaseValue, SumAttributeModifierRatios(m_classEntry->spelldamagesources()));
		SetModifierValue(unit_mods::HealingDone, unit_mod_type::BaseValue, SumAttributeModifierRatios(m_classEntry->healingsources()));

		// TODO: Apply item stats

		uint32 maxHealth = 0;
		uint32 maxMana = 0;
		if (m_classEntry)
		{
			for (int i = 0; i < m_classEntry->healthstatsources_size(); ++i)
			{
				const auto &statSource = m_classEntry->healthstatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					maxHealth += UnitStats::DeriveFromBaseWithFactor(Get<uint32>(object_fields::Stat + statSource.statid()), 20, statSource.factor());
				}
			}

			for (int i = 0; i < m_classEntry->manastatsources_size(); ++i)
			{
				const auto &statSource = m_classEntry->manastatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					maxMana += UnitStats::DeriveFromBaseWithFactor(Get<uint32>(object_fields::Stat + statSource.statid()), 20, statSource.factor());
				}
			}
		}

		// Calculate max health from stats
		maxHealth += levelStats->health();
		Set<uint32>(object_fields::MaxHealth, ApplyMaxHealthModifiers(maxHealth));
		CapHealth();

		maxMana += levelStats->mana();
		Set<uint32>(object_fields::MaxMana, maxMana);

		// Ensure mana is properly capped by max health
		if (Get<uint32>(object_fields::Mana) > maxMana)
		{
			Set<uint32>(object_fields::Mana, maxMana);
		}

		// Both accumulators are rebuilt from scratch on every refresh, so the flat terms below are
		// not added again on every call - and RefreshStats runs on login, on level up and on every
		// stat or equipment change.
		m_healthRegenPerTick = SumAttributeFieldRatios(m_classEntry->healthregensources());
		m_healthRegenPerTick += m_classEntry->healthregenpertick();
		m_healthRegenPerTick = std::max(m_healthRegenPerTick, 0.0f);

		m_manaRegenPerTick = SumAttributeFieldRatios(m_classEntry->manaregensources());
		m_manaRegenPerTick += m_classEntry->basemanaregenpertick();
		m_manaRegenPerTick = std::max(m_manaRegenPerTick, 0.0f);

		UpdateDamage();

		// Replicate the derived combat values the character sheet shows. This has to run last:
		// it reads the stat, regeneration and modifier values recomputed above.
		UpdateCombatStatFields();
	}

	void GamePlayerS::SetLevel(uint32 newLevel)
	{
		// Anything to do?
		if (newLevel == 0)
		{
			return;
		}

		ASSERT(m_classEntry);

		// Exceed max level?
		newLevel = std::min(newLevel, Get<uint32>(object_fields::MaxLevel));

		// Adjust stats. GameUnitS::SetLevel updates the Level field and calls RefreshStats, which
		// recomputes the attribute/talent point budgets via UpdateTotalAttributePoints/TalentPoints.
		GameUnitS::SetLevel(newLevel);

		// Update next level xp
		uint32 xpToNextLevel = 400 * newLevel; // Dummy default value
		if (static_cast<int32>(newLevel) - 1 >= m_classEntry->xptonextlevel_size())
		{
			if (m_classEntry->xptonextlevel_size() == 0)
			{
				WLOG("Class " << m_classEntry->name() << " has no experience points per level set, a default value will be used!");
			}
			else
			{
				WLOG("Class " << m_classEntry->name() << " has no experience points per level set for level " << newLevel << ", value from last level will be used!");
				xpToNextLevel = m_classEntry->xptonextlevel(m_classEntry->xptonextlevel_size() - 1);
			}
		}
		else
		{
			xpToNextLevel = m_classEntry->xptonextlevel(static_cast<int32>(newLevel) - 1);
		}

		Set<uint32>(object_fields::NextLevelXp, xpToNextLevel);

		// A pet following the character level grows with it.
		RefreshPersistentPetLevel();
	}

	void GamePlayerS::UpdateDamage()
	{
		uint32 attackSpeed = 2000;
		float minDamage = 1.0f;
		float maxDamage = 2.0f;

		// Derive min and max damage from wielded weapon if any
		std::shared_ptr<GameItemS> mainHandWeapon = m_inventory.GetWeaponByAttackType(weapon_attack::BaseAttack, true, true);
		if (mainHandWeapon != nullptr)
		{
			if (mainHandWeapon->GetEntry().has_damage())
			{
				minDamage = mainHandWeapon->GetEntry().damage().mindmg();
				maxDamage = mainHandWeapon->GetEntry().damage().maxdmg();
			}

			attackSpeed = mainHandWeapon->GetEntry().delay();
			if (attackSpeed == 0)
			{
				WLOG("Weapon " << mainHandWeapon->GetEntry().id() << " [" << mainHandWeapon->GetEntry().name() << "] had a delay of 0, using base attack speed instead!");
				attackSpeed = 2000;
			}
		}

		// Update attack speed value (the field carries it after attack speed auras)
		SetBaseAttackTime(attackSpeed);

		float baseValue = 0.0f;

		// Calculate base value base on class
		if (m_classEntry)
		{
			baseValue = static_cast<float>(Get<uint32>(object_fields::Level)) * m_classEntry->attackpowerperlevel();

			// Apply stat values
			for (int i = 0; i < m_classEntry->attackpowerstatsources_size(); ++i)
			{
				const auto &statSource = m_classEntry->attackpowerstatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					baseValue += GetAttributeFactorPart(statSource, static_cast<float>(Get<uint32>(object_fields::Stat + statSource.statid())));
				}
			}

			baseValue += m_classEntry->attackpoweroffset();
		}

		Set<float>(object_fields::AttackPower, baseValue);

		// 1 dps per 14 attack power
		// Attack power scales with the weapon's own speed, not the attack speed modified one.
		const float attackTime = static_cast<float>(attackSpeed) / 1000.0f;
		baseValue = baseValue / 14.0f * attackTime;

		Set<float>(object_fields::MinDamage, baseValue + minDamage);
		Set<float>(object_fields::MaxDamage, baseValue + maxDamage);
	}

	void GamePlayerS::UpdateArmor()
	{
		// Update armor value
		int32 armor = static_cast<int32>(GetCalculatedModifierValue(unit_mods::Armor));

		// Class
		if (m_classEntry)
		{
			// Apply stat values
			for (int i = 0; i < m_classEntry->armorstatsources_size(); ++i)
			{
				const auto &statSource = m_classEntry->armorstatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					armor += GetAttributeFactorPart(statSource, static_cast<float>(Get<uint32>(object_fields::Stat + statSource.statid())));
				}
			}
		}

		const int32 totalArmor = static_cast<int32>(GetModifierValue(unit_mods::Armor, unit_mod_type::TotalValue) * GetModifierValue(unit_mods::Armor, unit_mod_type::TotalPct));

		Set<int32>(object_fields::Armor, armor);
		Set<int32>(object_fields::PosStatArmor, totalArmor > 0 ? totalArmor : 0); // TODO
		Set<int32>(object_fields::NegStatArmor, totalArmor < 0 ? totalArmor : 0);
	}

	float GamePlayerS::GetBlockValue() const
	{
		// Item-sourced block value (e.g. shields).
		float blockValue = GameUnitS::GetBlockValue();

		// Add per-class attribute scaling (e.g. Fortitude contributes to block value).
		if (m_classEntry)
		{
			for (int i = 0; i < m_classEntry->blockvaluestatsources_size(); ++i)
			{
				const auto& statSource = m_classEntry->blockvaluestatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					blockValue += GetAttributeFactorPart(statSource, static_cast<float>(Get<uint32>(object_fields::Stat + statSource.statid())));
				}
			}
		}

		return std::max(0.0f, blockValue);
	}

	float GamePlayerS::CriticalBlockChance() const
	{
		if (!CanCriticalBlock())
		{
			return 0.0f;
		}

		// Base critical block chance from combat settings.
		float chance = GetCombatSettings().base_critical_block_chance();

		// Add per-class attribute scaling.
		if (m_classEntry)
		{
			for (int i = 0; i < m_classEntry->critblockchancestatsources_size(); ++i)
			{
				const auto& statSource = m_classEntry->critblockchancestatsources(i);
				if (statSource.statid() < MaxAttributes)
				{
					chance += GetAttributeFactorPart(statSource, static_cast<float>(Get<uint32>(object_fields::Stat + statSource.statid())));
				}
			}
		}

		return std::max(0.0f, std::min(chance, 100.0f));
	}

	void GamePlayerS::UpdateAttributePoints()
	{
		// Calculate available attribute points
		uint32 availableAttributePoints = m_totalAvailablePointsAtLevel;
		for (uint32 i = 0; i < m_attributePointEnhancements.size(); ++i)
		{
			const uint32 realPointsSpent = m_attributePointsSpent[i];
			if (realPointsSpent > availableAttributePoints)
			{
				// Points spent exceeds available points - reset everything!
				WLOG("Points spent is bigger than points available! Resetting spent points...");
				m_attributePointEnhancements.fill(0);
				m_attributePointsSpent.fill(0);
				availableAttributePoints = m_totalAvailablePointsAtLevel;
				break;
			}

			availableAttributePoints -= realPointsSpent;
		}

		// Update available attribute points
		Set<uint32>(object_fields::AvailableAttributePoints, availableAttributePoints);

		// Update attribute point costs and the assigned points
		for (uint32 i = 0; i < m_attributePointEnhancements.size(); ++i)
		{
			const uint8 cost = CalculateAttributeCost(m_attributePointEnhancements[i]);
			SetAttributeCost(i, cost);
			SetAttributeByte(object_fields::AttributePointsAssigned, i, static_cast<uint8>(std::min<uint32>(m_attributePointEnhancements[i], 0xFF)));
		}
	}

	void GamePlayerS::UpdateTalentPoints()
	{
		// Calculate available attribute points
		const uint32 availableTalentPoints = m_totalTalentPointsAtLevel;

		// Calculate points spent in talents
		uint32 spentPoints = 0;
		for (const auto &[talentId, rank] : m_talents)
		{
			spentPoints += rank + 1;
		}

		// Did we somehow exceed the available talent points? If so, we force a talent point reset here
		// because obviously something changed
		if (spentPoints > availableTalentPoints)
		{
			ResetTalents();
			spentPoints = 0;
		}

		// Update available attribute points
		Set<uint32>(object_fields::TalentPoints, availableTalentPoints - spentPoints);
	}

	void GamePlayerS::UpdateTotalAttributePoints()
	{
		m_totalAvailablePointsAtLevel = 0;
		if (!m_classEntry)
		{
			return;
		}

		// Character-wide total: derived from the character level (clamped to the class's defined levels).
		const uint32 level = Get<uint32>(object_fields::Level);
		const uint32 cap = std::min<uint32>(level, static_cast<uint32>(m_classEntry->levelbasevalues_size()));
		for (uint32 i = 0; i < cap; ++i)
		{
			m_totalAvailablePointsAtLevel += m_classEntry->levelbasevalues(i).attributepoints();
		}
	}

	void GamePlayerS::UpdateTotalTalentPoints()
	{
		m_totalTalentPointsAtLevel = 0;
		if (!m_classEntry)
		{
			return;
		}

		// Per-class total: derived from the active class's class level.
		const uint32 classLevel = GetActiveClassLevel();
		if (m_classEntry->classlevels_size() > 0)
		{
			const uint32 cap = std::min<uint32>(classLevel, static_cast<uint32>(m_classEntry->classlevels_size()));
			for (uint32 i = 0; i < cap; ++i)
			{
				m_totalTalentPointsAtLevel += m_classEntry->classlevels(i).talentpoints();
			}
		}
		else
		{
			// Legacy fallback: no class-level curve configured — talent points from the character
			// level base values (class level is frozen at 1 in this case).
			const uint32 cap = std::min<uint32>(classLevel, static_cast<uint32>(m_classEntry->levelbasevalues_size()));
			for (uint32 i = 0; i < cap; ++i)
			{
				m_totalTalentPointsAtLevel += m_classEntry->levelbasevalues(i).talentpoints();
			}
		}
	}

	uint32 GamePlayerS::GetActiveClassLevel() const
	{
		const uint32 activeId = Get<uint32>(object_fields::Class);
		for (const auto& classData : m_knownClasses)
		{
			if (classData.classId == activeId)
			{
				return classData.classLevel == 0 ? 1 : classData.classLevel;
			}
		}

		return 1;
	}

	uint32 GamePlayerS::GetActiveClassXp() const
	{
		const uint32 activeId = Get<uint32>(object_fields::Class);
		for (const auto& classData : m_knownClasses)
		{
			if (classData.classId == activeId)
			{
				return classData.classXp;
			}
		}

		return 0;
	}

	bool GamePlayerS::IsClassKnown(const uint32 classId) const
	{
		for (const auto& classData : m_knownClasses)
		{
			if (classData.classId == classId)
			{
				return true;
			}
		}

		return false;
	}

	CharacterClassData& GamePlayerS::GetOrCreateKnownClass(const uint32 classId)
	{
		for (auto& classData : m_knownClasses)
		{
			if (classData.classId == classId)
			{
				return classData;
			}
		}

		CharacterClassData classData;
		classData.classId = classId;
		classData.classLevel = 1;
		m_knownClasses.push_back(classData);
		return m_knownClasses.back();
	}

	void GamePlayerS::SyncActiveClassData()
	{
		// No active class yet — nothing to sync. Note class id 0 is a valid class (Mage), so guard on
		// whether a class is actually set rather than on the id being zero.
		if (!m_classEntry)
		{
			return;
		}

		const uint32 activeId = m_classEntry->id();
		CharacterClassData& data = GetOrCreateKnownClass(activeId);
		data.attributePointsSpent = m_attributePointEnhancements;
		data.attributeLayout = GetAttributeLayout();

		data.talentRanks.clear();
		for (const auto& [talentId, rank] : m_talents)
		{
			data.talentRanks[talentId] = static_cast<uint8>(rank);
		}
	}

	uint32 GamePlayerS::GetClassChangeSpellId(const uint32 classId) const
	{
		// Prefer the class's explicitly configured class-change spell.
		if (const proto::ClassEntry* classEntry = m_project.classes.getById(classId))
		{
			if (classEntry->class_change_spell() != 0)
			{
				return classEntry->class_change_spell();
			}
		}

		// Fallback: any spell the character knows that carries a ChangeClass effect targeting this
		// class. This is the spell the player actually cast / would cast to become the class, so it is
		// reliable even when the class data has no explicit class_change_spell set.
		for (const uint32 spellId : m_knownSpellIds)
		{
			const proto::SpellEntry* spell = m_project.spells.getById(spellId);
			if (!spell)
			{
				continue;
			}

			for (const auto& effect : spell->effects())
			{
				if (effect.type() == spell_effects::ChangeClass && static_cast<uint32>(effect.miscvaluea()) == classId)
				{
					return spell->id();
				}
			}
		}

		return 0;
	}

	std::vector<CharacterClassData> GamePlayerS::GetKnownClasses() const
	{
		std::vector<CharacterClassData> snapshot = m_knownClasses;

		const uint32 activeId = Get<uint32>(object_fields::Class);
		CharacterClassData* active = nullptr;
		for (auto& classData : snapshot)
		{
			if (classData.classId == activeId)
			{
				active = &classData;
				break;
			}
		}

		// Ensure the active class is represented, even if it is not yet in m_knownClasses. Class id 0
		// is a valid class (Mage), so validate against the class table rather than a non-zero id.
		if (!active && m_project.classes.getById(activeId) != nullptr)
		{
			CharacterClassData classData;
			classData.classId = activeId;
			classData.classLevel = GetActiveClassLevel();
			snapshot.push_back(classData);
			active = &snapshot.back();
		}

		if (active)
		{
			active->attributePointsSpent = m_attributePointEnhancements;
			active->attributeLayout = GetAttributeLayout();

			active->talentRanks.clear();
			for (const auto& [talentId, rank] : m_talents)
			{
				active->talentRanks[talentId] = static_cast<uint8>(rank);
			}
		}

		return snapshot;
	}

	void GamePlayerS::GrantClassSpells()
	{
		if (!m_classEntry)
		{
			return;
		}

		const uint32 level = Get<uint32>(object_fields::Level);
		for (const auto& classSpell : m_classEntry->spells())
		{
			if (classSpell.level() <= level)
			{
				AddSpell(classSpell.spell());
			}
		}
	}

	namespace
	{
		/// Talent spells are restored from per-class talent data rather than the persistent known-spell
		/// set, so they are excluded from the latter. A spell that is a rank of any talent counts as a
		/// talent spell even without the Talent attribute (talents may reuse an existing spell): talent
		/// spells are only ever obtained through the talent tree.
		bool IsTalentSpell(const proto::Project& project, const proto::SpellEntry& spell)
		{
			if (spell.attributes_size() > 1 && (spell.attributes(1) & spell_attributes_b::Talent) != 0)
			{
				return true;
			}

			for (const auto& talent : project.talents.getTemplates().entry())
			{
				for (const uint32 rankSpellId : talent.ranks())
				{
					if (rankSpellId == spell.id())
					{
						return true;
					}
				}
			}

			return false;
		}

		/// A proficiency spell grants the ability to use a weapon/armor subclass via a Proficiency
		/// effect. These spells typically carry no class mask (so the generic spellbook logic would
		/// treat them as persistent), yet they are class-bound: a proficiency must only be active while
		/// a class that actually grants it is the active class. They are identified purely by effect.
		bool IsProficiencySpell(const proto::SpellEntry& spell)
		{
			for (const auto& effect : spell.effects())
			{
				if (effect.type() == spell_effects::Proficiency)
				{
					return true;
				}
			}
			return false;
		}

		/// Class-change spells are persistent navigation abilities. They must remain active even when
		/// their class mask points at the class they switch to; otherwise neither the UI nor the server
		/// considers the spell castable while another class is active.
		bool IsClassChangeSpell(const proto::SpellEntry& spell)
		{
			for (const auto& effect : spell.effects())
			{
				if (effect.type() == spell_effects::ChangeClass)
				{
					return true;
				}
			}
			return false;
		}
	}

	void GamePlayerS::OnSpellLearned(const proto::SpellEntry& spell)
	{
		// Record every learned non-talent spell so it survives logout and class switches.
		if (!IsTalentSpell(m_project, spell))
		{
			m_knownSpellIds.insert(spell.id());
		}

		// Learning a class-change spell unlocks the ability to be that class: register it at class
		// level 1 right away (without switching to it) so it shows up in the known-class list. The
		// active class itself is acquired the moment its class-change spell is cast (see ChangeClass).
		for (const auto& effect : spell.effects())
		{
			if (effect.type() != spell_effects::ChangeClass)
			{
				continue;
			}

			// Note: class id 0 is a valid class (Mage), so only skip when the id is not a real class.
			const uint32 classId = static_cast<uint32>(effect.miscvaluea());
			if (m_project.classes.getById(classId) == nullptr)
			{
				continue;
			}

			bool alreadyKnown = false;
			for (const auto& classData : m_knownClasses)
			{
				if (classData.classId == classId)
				{
					alreadyKnown = true;
					break;
				}
			}

			if (!alreadyKnown)
			{
				GetOrCreateKnownClass(classId);
				knownClassesChanged();
			}
		}

		spellLearned(*this, spell);

		if (spell.id() == traversal_spells::Glider || spell.id() == traversal_spells::Dash)
		{
			UpdateMaxVigor();
		}
	}

	bool GamePlayerS::IsSpellGrantedByActiveClass(const proto::SpellEntry& spell) const
	{
		if (!m_classEntry)
		{
			return false;
		}

		for (const auto& classSpell : m_classEntry->spells())
		{
			if (classSpell.spell() == spell.id())
			{
				return true;
			}
		}

		return false;
	}

	bool GamePlayerS::IsSpellActiveForCurrentClass(const proto::SpellEntry& spell) const
	{
		if (IsClassChangeSpell(spell))
		{
			return true;
		}

		if (m_raceEntry && spell.racemask() != 0 && !(spell.racemask() & IdMaskBit(m_raceEntry->id())))
		{
			return false;
		}

		if (m_classEntry && spell.classmask() != 0 && !(spell.classmask() & IdMaskBit(m_classEntry->id())))
		{
			return false;
		}

		// Proficiency spells carry no class mask but are class-bound: they are only active while a class
		// that grants them (lists them in its ClassEntry.spells) is the active class. Without this they
		// would be treated as persistent and keep granting their proficiency after switching to a class
		// that should not have it (e.g. a Cleric retaining a Warrior's plate/shield proficiency).
		if (IsProficiencySpell(spell) && !IsSpellGrantedByActiveClass(spell))
		{
			return false;
		}

		// A follow-up rank of a talent spell (e.g. Fireball rank 2) is only usable while its talent is
		// learned. It stays in the known-spell set, so learning the talent again restores it.
		if (!IsTalentGateSatisfied(spell))
		{
			return false;
		}

		return true;
	}

	bool GamePlayerS::IsTalentGateSatisfied(const proto::SpellEntry& spell) const
	{
		const auto* talent = FindGatingTalent(spell, m_project.spells, m_project.talents);
		return talent == nullptr || HasTalent(talent->id());
	}

	void GamePlayerS::RefreshTalentGatedSpells()
	{
		// Collect first: AddSpell and RemoveSpell modify the spell sets.
		std::vector<uint32> toActivate;
		std::vector<uint32> toDeactivate;
		for (const uint32 spellId : m_knownSpellIds)
		{
			const auto* spell = m_project.spells.getById(spellId);
			if (!spell || FindGatingTalent(*spell, m_project.spells, m_project.talents) == nullptr)
			{
				continue;
			}

			const bool isActive = m_spells.contains(spell);
			const bool shouldBeActive = IsSpellActiveForCurrentClass(*spell);
			if (shouldBeActive && !isActive)
			{
				toActivate.push_back(spellId);
			}
			else if (!shouldBeActive && isActive)
			{
				toDeactivate.push_back(spellId);
			}
		}

		for (const uint32 spellId : toDeactivate)
		{
			RemoveSpell(spellId);
		}

		for (const uint32 spellId : toActivate)
		{
			AddSpell(spellId);
		}
	}

	void GamePlayerS::SetKnownSpells(const std::vector<uint32>& spellIds)
	{
		m_spells.clear();
		m_knownSpellIds.clear();

		for (const uint32 spellId : spellIds)
		{
			const auto* spell = m_project.spells.getById(spellId);
			if (!spell)
			{
				WLOG("Unknown spell " << spellId << " in known spell list for player " << log_hex_digit(GetGuid()));
				continue;
			}

			// Talent spells are restored separately from talent data.
			if (IsTalentSpell(m_project, *spell))
			{
				continue;
			}

			// Remember the spell across all classes, but only activate it (make it castable / visible
			// in the spellbook) if the current race/class can use it.
			m_knownSpellIds.insert(spellId);
			if (IsSpellActiveForCurrentClass(*spell))
			{
				m_spells.insert(spell);
			}
		}
	}

	bool GamePlayerS::AddEmote(const uint32 emoteId)
	{
		if (m_project.emotes.getById(emoteId) == nullptr)
		{
			WLOG("Tried to unlock unknown emote " << emoteId << " for player " << log_hex_digit(GetGuid()));
			return false;
		}

		if (!m_knownEmoteIds.insert(emoteId).second)
		{
			return false;
		}

		emoteLearned(emoteId);
		return true;
	}

	void GamePlayerS::GrantDefaultEmotes()
	{
		// Materialize every always-granted (default-known) emote into the character's persisted
		// emote set, as if it had always been learned. This keeps characters created before an
		// emote was added (or before the emote system existed) up to date on their next login.
		for (const auto& emote : m_project.emotes.getTemplates().entry())
		{
			if ((emote.flags() & emote_flags::DefaultKnown) == 0)
			{
				continue;
			}

			AddEmote(emote.id());
		}
	}

	void GamePlayerS::SetKnownEmotes(const std::vector<uint32>& emoteIds)
	{
		m_knownEmoteIds.clear();

		for (const uint32 emoteId : emoteIds)
		{
			if (m_project.emotes.getById(emoteId) == nullptr)
			{
				WLOG("Unknown emote " << emoteId << " in known emote list for player " << log_hex_digit(GetGuid()));
				continue;
			}

			m_knownEmoteIds.insert(emoteId);
		}
	}

	bool GamePlayerS::KnowsEmote(const uint32 emoteId) const
	{
		const auto* emote = m_project.emotes.getById(emoteId);
		if (!emote)
		{
			return false;
		}

		if ((emote->flags() & emote_flags::DefaultKnown) != 0)
		{
			return true;
		}

		return m_knownEmoteIds.contains(emoteId);
	}

	void GamePlayerS::ActivateKnownSpellsForCurrentClass()
	{
		// Deactivate class-bound spells the current class can't use (keeps persistent spells). Proficiency
		// spells are class-bound despite having no class mask, so they are considered here too - otherwise
		// a previous class's proficiency spell would linger in the spellbook and keep granting its
		// proficiency.
		std::vector<uint32> toRemove;
		for (const auto* spell : m_spells)
		{
			if (!spell)
			{
				continue;
			}

			const bool classBound = !IsClassChangeSpell(*spell) && (spell->classmask() != 0 || IsProficiencySpell(*spell));
			if (classBound && !IsSpellActiveForCurrentClass(*spell))
			{
				toRemove.push_back(spell->id());
			}
		}
		for (const uint32 spellId : toRemove)
		{
			RemoveSpell(spellId);
		}

		// Activate known spells the current class can use that aren't active yet.
		for (const uint32 spellId : m_knownSpellIds)
		{
			const auto* spell = m_project.spells.getById(spellId);
			if (!spell || m_spells.contains(spell))
			{
				continue;
			}

			if (IsSpellActiveForCurrentClass(*spell))
			{
				AddSpell(spellId);
			}
		}
	}

	void GamePlayerS::RefreshProficiencies()
	{
		// Build the proficiency set the currently-active passive spells grant. Proficiency spells are
		// ordinary passive spells (in a class's spell list or a race's initial spells) that carry a
		// Proficiency effect; deactivating a class's spells on a class switch must therefore drop the
		// proficiencies they granted, which the per-spell removal path does not do on its own.
		std::set<uint32> desired;
		for (const auto* spell : m_spells)
		{
			if (!spell || !(spell->attributes(0) & spell_attributes::Passive))
			{
				continue;
			}

			for (const auto& effect : spell->effects())
			{
				if (effect.type() == spell_effects::Proficiency && effect.miscvaluea() > 0)
				{
					desired.insert(static_cast<uint32>(effect.miscvaluea()));
				}
			}
		}

		// Apply only the difference so we emit the minimum number of client notifications.
		std::vector<uint32> toRemove;
		for (const uint32 proficiencyId : GetProficiencies())
		{
			if (!desired.contains(proficiencyId))
			{
				toRemove.push_back(proficiencyId);
			}
		}
		for (const uint32 proficiencyId : toRemove)
		{
			RemoveProficiency(proficiencyId);
		}

		for (const uint32 proficiencyId : desired)
		{
			AddProficiency(proficiencyId);
		}
	}

	float GamePlayerS::GetMeleeCritChanceFromAttributes() const
	{
		return m_classEntry ? SumAttributeModifierRatios(m_classEntry->meleecritsources()) : 0.0f;
	}

	float GamePlayerS::GetSpellCritChanceFromAttributes() const
	{
		return m_classEntry ? SumAttributeModifierRatios(m_classEntry->spellcritsources()) : 0.0f;
	}

	float GamePlayerS::GetCritDamageBonusFromAttributes() const
	{
		return m_classEntry ? SumAttributeModifierRatios(m_classEntry->critdamagesources()) : 0.0f;
	}

	float GamePlayerS::GetCritTakenReductionFromAttributes() const
	{
		return m_classEntry ? SumAttributeModifierRatios(m_classEntry->crittakensources()) : 0.0f;
	}

	float GamePlayerS::GetRageGenerationBonusPct() const
	{
		const float fromAttributes = m_classEntry ? SumAttributeModifierRatios(m_classEntry->ragegenerationsources()) : 0.0f;
		return GameUnitS::GetRageGenerationBonusPct() + fromAttributes;
	}

	float GamePlayerS::GetEnergyRegenBonusPct() const
	{
		// Reads the stat fields, which still hold the old values while RefreshStats settles the
		// regeneration earned so far.
		return m_classEntry ? SumAttributeFieldRatios(m_classEntry->energyregensources()) : 0.0f;
	}

	float GamePlayerS::GetDodgeChanceFromAttributes() const
	{
		return m_classEntry ? SumAttributeModifierRatios(m_classEntry->dodgesources()) : 0.0f;
	}

	uint32 GamePlayerS::GetAttributeLayout() const
	{
		return ComputeAttributeLayoutHash(m_project.attributes.getTemplates());
	}

	bool GamePlayerS::ApplyAttributeSpending(const CharacterClassData& classData)
	{
		const bool applied = ReplayAttributeSpending(classData);
		RefreshAttributeStages();
		return applied;
	}

	bool GamePlayerS::ReplayAttributeSpending(const CharacterClassData& classData)
	{
		// Start from a clean slate and re-derive the available points before replaying allocations so
		// each SpendAttributePoint validates against the correct, up-to-date budget.
		m_attributePointEnhancements.fill(0);
		m_attributePointsSpent.fill(0);
		RefreshStats();

		const bool anySpent = std::any_of(classData.attributePointsSpent.begin(), classData.attributePointsSpent.end(),
			[](const uint32 points) { return points > 0; });
		if (!anySpent)
		{
			return true;
		}

		// Spending made while a different set of attributes existed is meaningless now (an attribute
		// may be gone, or a new one may deserve points): refund everything so it can be spent again.
		// Layout 0 means the spending predates layout tracking; it is validated point by point below.
		if (classData.attributeLayout != 0 && classData.attributeLayout != GetAttributeLayout())
		{
			ILOG("Attributes changed since class " << classData.classId << " spent its attribute points - refunding all points");
			ResetAttributePoints();
			return false;
		}

		for (uint32 attribute = 0; attribute < MaxAttributes; ++attribute)
		{
			for (uint32 j = 0; j < classData.attributePointsSpent[attribute]; ++j)
			{
				if (!SpendAttributePoint(attribute))
				{
					WLOG("Saved attribute spending of class " << classData.classId << " no longer fits (attribute " << attribute << ") - refunding all points");
					ResetAttributePoints();
					return false;
				}
			}
		}

		return true;
	}

	bool GamePlayerS::IsClassAllowedForRace(const proto::ClassEntry& classEntry) const
	{
		// Without race data we cannot evaluate the restriction, so do not block.
		if (!m_raceEntry)
		{
			return true;
		}

		const uint32 classId = classEntry.id();

		// Prefer the explicit allowed-classes list when the race defines one.
		if (m_raceEntry->allowedclasses_size() > 0)
		{
			for (const uint32 allowedClassId : m_raceEntry->allowedclasses())
			{
				if (allowedClassId == classId)
				{
					return true;
				}
			}

			return false;
		}

		// Fallback for races without an explicit list: mirror the data used at character creation -
		// the race must provide class-specific initial data (spells, items or action buttons) for
		// this class to be a legal race/class combination.
		return m_raceEntry->initialspells().count(classId) > 0
			|| m_raceEntry->initialitems().count(classId) > 0
			|| m_raceEntry->initialactionbuttons().count(classId) > 0;
	}

	bool GamePlayerS::ChangeClass(const uint32 newClassId)
	{
		DLOG("Player " << log_hex_digit(GetGuid()) << " is attempting to change class to " << newClassId);

		const proto::ClassEntry* newClass = m_project.classes.getById(newClassId);
		if (!newClass)
		{
			WLOG("ChangeClass failed: unknown class id " << newClassId);
			return false;
		}

		if (newClass->levelbasevalues_size() == 0)
		{
			WLOG("ChangeClass failed: class " << newClassId << " has no level base values configured");
			return false;
		}

		// Already the active class?
		if (m_classEntry && m_classEntry->id() == newClassId)
		{
			WLOG("ChangeClass failed: player is already in class " << newClassId);
			return false;
		}

		// Cannot switch class while in combat.
		if (IsInCombat())
		{
			WLOG("ChangeClass refused: player is in combat");
			return false;
		}

		// Determine whether the class is already known. Known classes can always be switched to; only
		// acquiring a brand new class is gated by race legality.
		bool isKnown = false;
		for (const auto& classData : m_knownClasses)
		{
			if (classData.classId == newClassId)
			{
				isKnown = true;
				break;
			}
		}

		if (!isKnown && !IsClassAllowedForRace(*newClass))
		{
			WLOG("ChangeClass refused: race may not become class " << newClassId);
			return false;
		}

		// Pets belong to the class that summoned them: the persistent pet is stored (and stays stored
		// until its class is active again and it is summoned), temporary pets go away.
		DismissPersistentPet(false);
		if (FindPets())
		{
			FindPets()->DespawnTemporaryPets();
		}

		// Suppress per-spell learn/unlearn and talent-reset client notifications during the rebuild;
		// a single consolidated spellbook refresh is sent afterwards (see classChanged below).
		m_classSwitchInProgress = true;

		// 1. Persist the current active class's live state (talents + attribute spending) before we
		// tear it down, so returning to it later restores everything.
		SyncActiveClassData();

		// 2. Clear the old class's talents (talent spells are restored from the new class's data). The
		// old class's other spells are deactivated below once the new class is active; they remain in
		// the known-spell set so they are preserved and re-activated when switching back.
		ResetTalents();

		// 3. Ensure the target class exists in the known set (level 1 if newly acquired).
		CharacterClassData& newData = GetOrCreateKnownClass(newClassId);

		// 4. Switch the active class identity.
		m_classEntry = newClass;
		Set<int32>(object_fields::Class, static_cast<int32>(newClass->id()));
		Set<int32>(object_fields::PowerType, newClass->powertype());
		Set<int32>(object_fields::MaxLevel, newClass->levelbasevalues_size());

		// Guard against a class that defines fewer levels than the current character level.
		const uint32 charLevel = Get<uint32>(object_fields::Level);
		const uint32 maxLevel = static_cast<uint32>(newClass->levelbasevalues_size());
		if (maxLevel > 0 && charLevel > maxLevel)
		{
			WLOG("ChangeClass: clamping character level " << charLevel << " to new class max level " << maxLevel);
			Set<int32>(object_fields::Level, static_cast<int32>(maxLevel));
		}

		// 5. Apply the target class's attribute-spending profile.
		ApplyAttributeSpending(newData);

		// 6. Strip every equipped item's stat contribution while the OLD class's proficiencies are still
		// in effect (no new proficiency has been granted yet). ApplyItemStats only removes what it would
		// have applied, so this cleanly zeroes the item contribution without touching items the old class
		// could not use anyway. It must run before the spellbook rebuild grants the new class's
		// proficiency passives.
		m_inventory.ApplyAllEquippedItemStats(false);

		// 7. Rebuild the spellbook for the new class: deactivate the previous class's spells, re-activate
		// any previously-learned spells of the new class, grant its default class spells, restore talents.
		ActivateKnownSpellsForCurrentClass();
		GrantClassSpells();
		InitializeTalents(newData.talentRanks);
		RefreshAttributeStages();

		// 8. Recompute proficiencies from the now-active spell set (drops the old class's proficiencies,
		// adds the new class's), then re-apply equipped item stats: the proficiency guard in
		// ApplyItemStats lets only items the new class can use contribute again. Finally flag/hide any
		// equipped item the new class can no longer use so the client renders it as disabled.
		RefreshProficiencies();
		m_inventory.ApplyAllEquippedItemStats(true);
		m_inventory.RevalidateEquippedItems();

		// 9. Refresh stats and top up resources after the power-type / stat change.
		RefreshStats();
		Set<uint32>(object_fields::Health, GetMaxHealth());
		Set<uint32>(object_fields::Mana, Get<uint32>(object_fields::MaxMana));

		m_classSwitchInProgress = false;

		// Notify listeners (e.g. the world Player) so they can send a single consolidated spellbook
		// refresh to the client now that the switch is complete.
		classChanged();

		DLOG("Player " << log_hex_digit(GetGuid()) << " switched to class " << newClassId);
		return true;
	}

	const String &GamePlayerS::GetName() const
	{
		return m_name;
	}

	bool GamePlayerS::IsGameMaster() const
	{
		return m_isGameMaster;
	}

	void GamePlayerS::SetIsGameMaster(bool isGameMaster)
	{
		m_isGameMaster = isGameMaster;
	}

	void GamePlayerS::UpdateStat(const int32 stat)
	{
		// Validate stat
		if (stat < 0 || stat >= static_cast<int32>(MaxAttributes))
		{
			return;
		}

		// Determine unit mod
		const UnitMods mod = GetUnitModByStat(stat);

		// Calculate values
		const float totalVal = GetModifierValue(mod, unit_mod_type::TotalValue);
		const float value = GetCalculatedModifierValue(mod);

		Set<int32>(object_fields::Stat + stat, static_cast<int32>(value));
		Set<int32>(object_fields::PosStat + stat, totalVal > 0 ? static_cast<int32>(totalVal) : 0);
		Set<int32>(object_fields::NegStat + stat, totalVal < 0 ? static_cast<int32>(totalVal) : 0);
	}

	void GamePlayerS::RecalculateTotalAttributePointsConsumed(const uint32 attribute)
	{
		ASSERT(attribute < MaxAttributes);

		m_attributePointsSpent[attribute] = 0;

		for (uint32 i = 1; i <= m_attributePointEnhancements[attribute]; ++i)
		{
			m_attributePointsSpent[attribute] += CalculateAttributeCost(i - 1);
		}
	}

	void GamePlayerS::ApplyMovementInfo(const MovementInfo &info)
	{
		// Call parent implementation first
		GameUnitS::ApplyMovementInfo(info);

		// Vigor only regenerates on the ground. Landing (or leaving it) is a transition. Swimming
		// counts as grounded on purpose: only falling and gliding stop the regeneration.
		const bool grounded = (info.movementFlags & (movement_flags::Falling | movement_flags::Gliding)) == 0;
		if (grounded != m_vigor.IsGrounded())
		{
			m_vigor.SetGrounded(GetAsyncTimeMs(), grounded);
			OnVigorTransition();
		}

		UpdateBreath();

		// Height safety check - kill player if they fall below the death threshold
		constexpr float DeathHeight = -50.0f;
		if (info.position.y < DeathHeight)
		{
			// Player has fallen out of the world, kill them to prevent getting stuck
			Kill(nullptr);
		}
	}

	io::Writer &operator<<(io::Writer &w, GamePlayerS const &object)
	{
		// Write super class data
		w << reinterpret_cast<GameUnitS const &>(object);
		w << object.m_inventory;
		w << io::write_range(object.m_attributePointEnhancements);

		// Write known spell ids
		w << io::write<uint32>(object.m_spells.size());
		for (const auto &spell : object.m_spells)
		{
			w << io::write<uint32>(spell->id());
		}

		// Write the full known-spell set (preserves spells of inactive classes).
		w << io::write<uint32>(static_cast<uint32>(object.m_knownSpellIds.size()));
		for (const uint32 spellId : object.m_knownSpellIds)
		{
			w << io::write<uint32>(spellId);
		}

		// Write talent data
		w << io::write<uint32>(object.m_talents.size());
		for (const auto &[talentId, rank] : object.m_talents)
		{
			w << io::write<uint32>(talentId);
			w << io::write<uint8>(rank);
		}

		// Write all known classes (active entry reflects the live talents / attribute spending).
		const std::vector<CharacterClassData> knownClasses = object.GetKnownClasses();
		w << io::write<uint8>(static_cast<uint8>(knownClasses.size()));
		for (const auto& classData : knownClasses)
		{
			w << classData;
		}

		// Write persistable auras (non-passive, non-equipment) as remaining-duration snapshots.
		const std::vector<PersistentAuraData> persistentAuras = object.GetPersistentAuras();
		w << io::write<uint16>(static_cast<uint16>(persistentAuras.size()));
		for (const auto& aura : persistentAuras)
		{
			w << aura;
		}

		// Write active spell cooldowns as remaining-millisecond snapshots.
		const std::vector<PersistentCooldownData> persistentCooldowns = object.GetPersistentCooldowns();
		w << io::write<uint16>(static_cast<uint16>(persistentCooldowns.size()));
		for (const auto& cooldown : persistentCooldowns)
		{
			w << cooldown;
		}

		// Write the unlocked (non-default) emote set.
		w << io::write<uint16>(static_cast<uint16>(object.m_knownEmoteIds.size()));
		for (const uint32 emoteId : object.m_knownEmoteIds)
		{
			w << io::write<uint32>(emoteId);
		}

		// Write the trade skills.
		const std::vector<TradeSkillData> tradeSkills = object.m_tradeSkills.GetAll();
		w << io::write<uint8>(static_cast<uint8>(tradeSkills.size()));
		for (const TradeSkillData& skill : tradeSkills)
		{
			w << skill;
		}

		return w;
	}

	io::Reader &operator>>(io::Reader &r, GamePlayerS &object)
	{
		// Read super class data
		r >> reinterpret_cast<GameUnitS &>(object);
		r >> object.m_inventory;
		r >> io::read_range(object.m_attributePointEnhancements);
		// Read spells. Loops stop once the reader has failed so a truncated stream cannot spin on garbage counts.
		uint32 spellCount = 0;
		r >> io::read<uint32>(spellCount);
		object.m_spells.clear();
		for (uint32 i = 0; i < spellCount && r; ++i)
		{
			uint32 spellId;
			r >> io::read<uint32>(spellId);

			const auto *spell = object.GetProject().spells.getById(spellId);
			if (spell)
			{
				object.m_spells.emplace(spell);
			}
		}

		// Read the full known-spell set.
		uint32 knownSpellCount = 0;
		r >> io::read<uint32>(knownSpellCount);
		object.m_knownSpellIds.clear();
		for (uint32 i = 0; i < knownSpellCount && r; ++i)
		{
			uint32 spellId = 0;
			r >> io::read<uint32>(spellId);
			object.m_knownSpellIds.insert(spellId);
		}

		// Read talent data
		uint32 talentCount = 0;
		r >> io::read<uint32>(talentCount);
		object.m_talents.clear();
		for (uint32 i = 0; i < talentCount && r; ++i)
		{
			uint32 talentId;
			uint8 rank;
			r >> io::read<uint32>(talentId);
			r >> io::read<uint8>(rank);

			object.m_talents[talentId] = rank;
		}

		// Read all known classes.
		uint8 classCount = 0;
		r >> io::read<uint8>(classCount);
		object.m_knownClasses.clear();
		object.m_knownClasses.reserve(classCount);
		for (uint8 i = 0; i < classCount && r; ++i)
		{
			CharacterClassData classData;
			r >> classData;
			object.m_knownClasses.push_back(std::move(classData));
		}

		// Read persisted auras into a transient snapshot (the realm server forwards/persists these
		// rather than applying them to this reconstructed object).
		uint16 auraCount = 0;
		r >> io::read<uint16>(auraCount);
		object.m_deserializedAuras.clear();
		object.m_deserializedAuras.reserve(auraCount);
		for (uint16 i = 0; i < auraCount && r; ++i)
		{
			PersistentAuraData aura;
			r >> aura;
			object.m_deserializedAuras.push_back(std::move(aura));
		}

		// Read persisted cooldowns into a transient snapshot.
		uint16 cooldownCount = 0;
		r >> io::read<uint16>(cooldownCount);
		object.m_deserializedCooldowns.clear();
		object.m_deserializedCooldowns.reserve(cooldownCount);
		for (uint16 i = 0; i < cooldownCount && r; ++i)
		{
			PersistentCooldownData cooldown;
			r >> cooldown;
			object.m_deserializedCooldowns.push_back(cooldown);
		}

		// Read the unlocked (non-default) emote set.
		uint16 emoteCount = 0;
		r >> io::read<uint16>(emoteCount);
		object.m_knownEmoteIds.clear();
		for (uint16 i = 0; i < emoteCount && r; ++i)
		{
			uint32 emoteId = 0;
			r >> io::read<uint32>(emoteId);
			object.m_knownEmoteIds.insert(emoteId);
		}

		// Read the trade skills. Tolerate a stream that ends here (written before they existed).
		std::vector<TradeSkillData> tradeSkills;
		uint8 tradeSkillCount = 0;
		const bool okBefore = static_cast<bool>(r);
		if (r >> io::read<uint8>(tradeSkillCount))
		{
			// A truncated entry keeps the entries read so far; the read still fails.
			for (uint8 i = 0; i < tradeSkillCount; ++i)
			{
				TradeSkillData skill;
				if (!(r >> skill))
				{
					break;
				}

				tradeSkills.push_back(skill);
			}
		}
		else if (okBefore)
		{
			// Only a missing trailer is tolerated; an earlier failure must stay a failure.
			r.setSuccess();
		}

		object.m_tradeSkills.SetAll(tradeSkills);

		for (uint32 i = 0; i < MaxAttributes; ++i)
		{
			object.RecalculateTotalAttributePointsConsumed(i);
		}

		return r;
	}
}
