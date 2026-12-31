// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/bag_slots.h"
#include "game/movement_info.h"
#include "game/movement_type.h"
#include "game/object_type_id.h"
#include "game/spell.h"
#include "game/trade_skill.h"
#include "math/vector3.h"

#include <array>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace mmo
{
	/// @brief Lightweight unit representation for the bot framework.
	/// 
	/// Unlike GameUnitC which depends on Scene, Entity, and rendering infrastructure,
	/// BotUnit stores only the essential data needed for bot decision-making.
	/// This class represents both players and creatures (NPCs) in the game world.
	class BotUnit final
	{
	public:
		struct AuraState final
		{
			uint32 spellId { 0 };
			uint32 remainingMs { 0 };
			uint64 casterGuid { 0 };
			std::vector<int32> basePoints;
			uint8 stackCount { 1 };
		};

		struct CooldownState final
		{
			uint32 spellId { 0 };
			GameTime startedAtMs { 0 };
			GameTime durationMs { 0 };
			GameTime endsAtMs { 0 };
		};

		struct CastState final
		{
			enum class Status
			{
				None,
				Pending,
				Started,
				Succeeded,
				Failed,
			};

			Status status { Status::None };
			uint32 spellId { 0 };
			GameTime requestedAtMs { 0 };
			GameTime updatedAtMs { 0 };
			uint32 targetFlags { 0 };
			uint64 unitTargetGuid { 0 };
			SpellCastResult failureReason { spell_cast_result::CastOkay };
		};

	public:
		/// @brief Default constructor.
		BotUnit() = default;

		/// @brief Constructs a BotUnit with the given GUID and type.
		/// @param guid The unique identifier for this unit.
		/// @param typeId The type of the object (Unit or Player).
		explicit BotUnit(uint64 guid, ObjectTypeId typeId);

	public:
		// ============================================================
		// Identity
		// ============================================================

		/// @brief Gets the unique identifier for this unit.
		/// @return The GUID of this unit.
		uint64 GetGuid() const { return m_guid; }

		/// @brief Gets the object type ID.
		/// @return The type ID (Unit or Player).
		ObjectTypeId GetTypeId() const { return m_typeId; }

		/// @brief Gets the creature/NPC template entry ID.
		/// @return The entry ID for creatures, 0 for players.
		uint32 GetEntry() const { return m_entry; }

		/// @brief Gets the display name of the unit.
		/// @return The name (for players) or empty string (for creatures without name query).
		const std::string& GetName() const { return m_name; }

		/// @brief Checks if this unit is a player character.
		/// @return True if this is a player, false if it's a creature/NPC.
		bool IsPlayer() const { return m_typeId == ObjectTypeId::Player; }

		/// @brief Checks if this unit is a creature/NPC.
		/// @return True if this is a creature, false if it's a player.
		bool IsCreature() const { return m_typeId == ObjectTypeId::Unit; }

		// ============================================================
		// Position & Movement
		// ============================================================

		/// @brief Gets the current position of the unit.
		/// @return The position in world coordinates.
		const Vector3& GetPosition() const { return m_position; }

		/// @brief Where the unit is at a given time: along the path of a move the server announced
		///        (a creature walking up to the group), else where it last was. GetPosition() is the
		///        end of such a path, already while the unit is still on its way there.
		/// @param nowMs The time, on the same clock SetMovePath was given.
		Vector3 GetPositionAt(GameTime nowMs) const;

		/// @brief Records a move the server announced: the points from where the unit starts to
		///        its destination, walked from startMs for durationMs.
		void SetMovePath(std::vector<Vector3> points, GameTime startMs, GameTime durationMs);

		/// @brief Gets the facing direction of the unit.
		/// @return The facing direction in radians.
		Radian GetFacing() const { return m_facing; }

		/// @brief Gets the movement information of the unit.
		/// @return The current movement state.
		const MovementInfo& GetMovementInfo() const { return m_movementInfo; }

		/// @brief Gets the movement speed for a specific movement type.
		/// @param type The movement type (Walk, Run, etc.).
		/// @return The speed value.
		float GetSpeed(MovementType type) const;

		/// @brief Calculates the distance to another point.
		/// @param point The target point.
		/// @return The distance in world units.
		float GetDistanceTo(const Vector3& point) const;

		/// @brief Calculates the squared distance to another point (faster than GetDistanceTo).
		/// @param point The target point.
		/// @return The squared distance.
		float GetDistanceToSquared(const Vector3& point) const;

		/// @brief Calculates the distance to another unit.
		/// @param other The other unit.
		/// @return The distance in world units.
		float GetDistanceTo(const BotUnit& other) const;

		// ============================================================
		// Stats & State
		// ============================================================

		/// @brief Gets the level of the unit.
		/// @return The level.
		uint32 GetLevel() const { return m_level; }

		/// @brief Gets the current health of the unit.
		/// @return The current health points.
		uint32 GetHealth() const { return m_health; }

		/// @brief Gets the maximum health of the unit.
		/// @return The maximum health points.
		uint32 GetMaxHealth() const { return m_maxHealth; }

		/// @brief Gets the health as a percentage (0.0 to 1.0).
		/// @return The health percentage.
		float GetHealthPercent() const;

		/// @brief Gets the active power type.
		PowerType GetPowerType() const { return m_powerType; }

		/// @brief Gets the current active power value.
		uint32 GetPower() const { return m_power; }

		/// @brief Gets the maximum active power value.
		uint32 GetMaxPower() const { return m_maxPower; }

		/// @brief Gets the active power as a percentage (0.0 to 1.0).
		float GetPowerPercent() const;

		/// @brief Gets the faction template ID.
		/// @return The faction template ID.
		uint32 GetFactionTemplate() const { return m_factionTemplate; }

		/// @brief Gets the display ID (model).
		/// @return The display ID.
		uint32 GetDisplayId() const { return m_displayId; }

		/// @brief Gets the unit flags.
		/// @return The unit flags bitmask.
		uint32 GetUnitFlags() const { return m_unitFlags; }

		/// @brief Gets the NPC flags.
		/// @return The NPC flags bitmask.
		uint32 GetNpcFlags() const { return m_npcFlags; }

		/// @brief Gets the GUID of the unit's current target.
		/// @return The target GUID, or 0 if no target.
		uint64 GetTargetGuid() const { return m_targetGuid; }

		/// @brief Gets the guid of the unit's owner (object_fields::Owner).
		/// @return The owner GUID, or 0 if the unit has no owner.
		uint64 GetOwnerGuid() const { return m_ownerGuid; }

		/// @brief Gets the replicated stand state (unit_stand_state::Type).
		uint32 GetStandState() const { return m_standState; }

		/// @brief Gets the active mood emote id (0 = neutral).
		uint32 GetMoodEmote() const { return m_moodEmote; }

		/// @brief Gets the selected special idle pose variant emote id (0 = default).
		uint32 GetIdlePoseEmote() const { return m_idlePoseEmote; }

		/// @brief Gets the selected sitting pose variant emote id (0 = default).
		uint32 GetSitPoseEmote() const { return m_sitPoseEmote; }

		/// @brief Gets the selected sleeping pose variant emote id (0 = default).
		uint32 GetSleepPoseEmote() const { return m_sleepPoseEmote; }

		// ============================================================
		// Spellbook & Combat Runtime State
		// ============================================================

		/// @brief Gets whether the unit knows a specific spell.
		bool KnowsSpell(uint32 spellId) const;

		/// @brief Gets the known spell ids.
		std::vector<uint32> GetKnownSpellIds() const;

		/// @brief Gets whether a visible aura with the given spell id is currently mirrored.
		bool HasAura(uint32 spellId) const;

		/// @brief Gets visible self auras mirrored from the realm stream.
		const std::vector<AuraState>& GetVisibleAuras() const { return m_visibleAuras; }

		/// @brief Gets whether a spell is currently considered on cooldown.
		bool IsSpellOnCooldown(uint32 spellId, GameTime nowMs) const;

		/// @brief Gets remaining cooldown time in milliseconds for a spell.
		GameTime GetSpellCooldownRemaining(uint32 spellId, GameTime nowMs) const;

		/// @brief Gets active cooldown snapshots that have not expired.
		std::vector<CooldownState> GetActiveCooldowns(GameTime nowMs) const;

		/// @brief Gets the last cast lifecycle state mirrored for this unit.
		const CastState& GetLastCastState() const { return m_lastCastState; }

		// ============================================================
		// State Queries
		// ============================================================

		/// @brief Checks if the unit is alive.
		/// @return True if health > 0, false otherwise.
		bool IsAlive() const { return m_health > 0; }

		/// @brief Checks if the unit is dead.
		/// @return True if health == 0, false otherwise.
		bool IsDead() const { return m_health == 0; }

		/// @brief Checks if the unit is in combat.
		/// @return True if the InCombat flag is set.
		bool IsInCombat() const;

		/// @brief Checks if the unit is moving.
		/// @return True if any movement flag is set.
		bool IsMoving() const;

		/// @brief Checks if this unit is targeting the specified unit.
		/// @param targetGuid The GUID to check against.
		/// @return True if this unit is targeting the specified GUID.
		bool IsTargeting(uint64 targetGuid) const { return m_targetGuid == targetGuid; }

		// ============================================================
		// Faction/Relationship Queries (Simplified)
		// ============================================================

		/// @brief Checks if this unit is hostile to another unit (simplified check).
		/// 
		/// This is a simplified hostility check based on faction templates.
		/// For full accuracy, faction data would need to be loaded from proto files.
		/// 
		/// Current logic:
		/// - Players are never hostile to other players in this simplified check
		/// - Creatures with certain faction templates may be hostile
		/// 
		/// @param other The other unit to check against.
		/// @return True if this unit is hostile to the other unit.
		bool IsHostileTo(const BotUnit& other) const;

		/// @brief Checks if this unit is friendly to another unit (simplified check).
		/// @param other The other unit to check against.
		/// @return True if this unit is friendly to the other unit.
		bool IsFriendlyTo(const BotUnit& other) const;

		/// @brief Gets the guid the reaction checks treat this unit as: its owner if it has one,
		/// otherwise its own guid.
		uint64 GetReactionOwnerGuid() const;

		/// @brief Checks whether this unit is owned by a player (a player's pet, summon or totem).
		bool IsOwnedByPlayer() const;

		/// @brief Checks if this unit can be attacked by the specified unit.
		/// 
		/// This considers neutral creatures (like boars) as attackable even if
		/// they are not actively hostile. A unit is attackable if:
		/// - It is not the same unit
		/// - It is alive
		/// - It is a creature without NPC flags (vendor, quest giver, etc.)
		/// 
		/// @param attacker The unit that wants to attack this unit.
		/// @return True if this unit can be attacked.
		bool IsAttackableBy(const BotUnit& attacker) const;

		// ============================================================
		// Setters (for BotObjectManager to update)
		// ============================================================

		/// @brief Sets the entry ID.
		void SetEntry(uint32 entry) { m_entry = entry; }

		/// @brief Sets the name.
		void SetName(const std::string& name) { m_name = name; }

		/// @brief Sets the position.
		void SetPosition(const Vector3& position) { m_position = position; }

		/// @brief Sets the facing direction.
		void SetFacing(Radian facing) { m_facing = facing; }

		/// @brief Sets the movement information.
		void SetMovementInfo(const MovementInfo& info);

		/// @brief Sets a movement speed.
		void SetSpeed(MovementType type, float speed);

		/// @brief Sets all movement speeds from an array.
		void SetSpeeds(const std::array<float, static_cast<size_t>(MovementType::Count)>& speeds);

		/// @brief Sets the level.
		void SetLevel(uint32 level) { m_level = level; }

		/// @brief Sets the current health.
		void SetHealth(uint32 health) { m_health = health; }

		/// @brief Sets the maximum health.
		void SetMaxHealth(uint32 maxHealth) { m_maxHealth = maxHealth; }

		/// @brief Sets the money amount (players only).
		void SetMoney(uint32 money) { m_money = money; }

		/// @brief Gets the money amount in copper (players only).
		uint32 GetMoney() const { return m_money; }

		/// @brief Sets the number of purchased bank bag slots (players only).
		void SetBankBagSlotCount(uint32 count) { m_bankBagSlotCount = count; }

		/// @brief Gets the number of purchased bank bag slots (players only).
		uint32 GetBankBagSlotCount() const { return m_bankBagSlotCount; }

		/// Stores whether looted items go into the realm bags first (own character only).
		void SetLootToRealmBags(const bool enabled) { m_lootToRealmBags = enabled; }

		/// Whether looted items go into the realm bags first. Known for the own character only.
		bool IsLootToRealmBags() const { return m_lootToRealmBags; }

		/// @brief Sets how many bag slots of a kind are bought (players only).
		void SetBagSlotCount(const bag_slot_kind::Type kind, const uint32 count) { m_bagSlotCounts[kind] = count; }

		/// @brief Gets how many bag slots of a kind are bought (players only).
		uint32 GetBagSlotCount(const bag_slot_kind::Type kind) const { return m_bagSlotCounts[kind]; }

		/// @brief Sets the current experience points (players only).
		void SetXp(uint32 xp) { m_xp = xp; }

		/// @brief Sets the active class id (players only; 0 mage, 1 warrior, 2 cleric, ...).
		void SetClassId(uint32 classId) { m_classId = classId; }

		/// @brief Gets the active class id (players only).
		uint32 GetClassId() const { return m_classId; }

		/// @brief Records that the unit started casting a spell, and when the cast will finish.
		void SetCurrentCast(uint32 spellId, GameTime endMs) { m_currentCastSpell = spellId; m_currentCastEndMs = endMs; }

		/// @brief The spell the unit is casting at the given time, or 0. A cast the server
		///        interrupted early still reads as running until its planned end.
		uint32 GetCurrentCast(GameTime nowMs) const { return nowMs < m_currentCastEndMs ? m_currentCastSpell : 0; }

		/// @brief Sets the unspent talent points (the bot's own player only).
		void SetTalentPoints(uint32 points) { m_talentPoints = points; }

		/// @brief Gets the unspent talent points (the bot's own player only).
		uint32 GetTalentPoints() const { return m_talentPoints; }

		/// @brief Sets the unspent attribute points (the bot's own player only).
		void SetAvailableAttributePoints(uint32 points) { m_availableAttributePoints = points; }

		/// @brief Gets the unspent attribute points (the bot's own player only).
		uint32 GetAvailableAttributePoints() const { return m_availableAttributePoints; }

		/// @brief Sets the total value of an attribute (attribute id < MaxAttributes).
		void SetAttribute(uint32 attributeId, int32 value) { if (attributeId < MaxAttributes) { m_attributes[attributeId] = value; } }

		/// @brief Gets the total value of an attribute, 0 for an unknown attribute id.
		int32 GetAttribute(uint32 attributeId) const { return attributeId < MaxAttributes ? m_attributes[attributeId] : 0; }

		/// @brief Sets how many points the player assigned to an attribute (attribute id < MaxAttributes).
		void SetAssignedAttributePoints(uint32 attributeId, uint8 points) { if (attributeId < MaxAttributes) { m_assignedAttributePoints[attributeId] = points; } }

		/// @brief Gets how many points the player assigned to an attribute, 0 for an unknown attribute id.
		uint8 GetAssignedAttributePoints(uint32 attributeId) const { return attributeId < MaxAttributes ? m_assignedAttributePoints[attributeId] : 0; }

		/// @brief Sets the replicated melee attack power (players only).
		void SetAttackPower(float attackPower) { m_attackPower = attackPower; }

		/// @brief Gets the replicated melee attack power (players only).
		float GetAttackPower() const { return m_attackPower; }

		/// @brief Gets the current experience points (players only).
		uint32 GetXp() const { return m_xp; }

		/// @brief Sets the experience points required for the next level (players only).
		void SetNextLevelXp(uint32 nextLevelXp) { m_nextLevelXp = nextLevelXp; }

		/// @brief Gets the experience points required for the next level (players only).
		uint32 GetNextLevelXp() const { return m_nextLevelXp; }

		/// @brief Sets the replicated Vigor (the bot's own player only).
		void SetVigor(float vigor) { m_vigor = vigor; }

		/// @brief Sets the replicated maximum Vigor (the bot's own player only).
		void SetMaxVigor(float maxVigor) { m_maxVigor = maxVigor; }

		/// @brief Gets the Vigor the server last replicated. It only changes on transitions (an ability
		///        starting or ending), so a drain in progress is not visible until it ends.
		float GetVigor() const { return m_vigor; }

		/// @brief Gets the replicated maximum Vigor (0 while no traversal ability is known).
		float GetMaxVigor() const { return m_maxVigor; }

		/// @brief Sets the active power snapshot.
		void SetPower(PowerType powerType, uint32 power, uint32 maxPower);

		/// @brief Sets the faction template ID.
		void SetFactionTemplate(uint32 factionTemplate) { m_factionTemplate = factionTemplate; }

		/// @brief Sets the display ID.
		void SetDisplayId(uint32 displayId) { m_displayId = displayId; }

		/// @brief Sets the unit flags.
		void SetUnitFlags(uint32 flags) { m_unitFlags = flags; }

		/// @brief Sets the NPC flags.
		void SetNpcFlags(uint32 flags) { m_npcFlags = flags; }

		/// @brief Sets the target GUID.
		void SetTargetGuid(uint64 targetGuid) { m_targetGuid = targetGuid; }

		/// @brief Sets the guid of the unit's owner (object_fields::Owner), 0 if it has none.
		void SetOwnerGuid(uint64 ownerGuid) { m_ownerGuid = ownerGuid; }

		/// @brief Sets the replicated stand state.
		void SetStandState(uint32 standState) { m_standState = standState; }

		/// @brief Sets the active mood emote id.
		void SetMoodEmote(uint32 emoteId) { m_moodEmote = emoteId; }

		/// @brief Sets the selected special idle pose variant emote id.
		void SetIdlePoseEmote(uint32 emoteId) { m_idlePoseEmote = emoteId; }

		/// @brief Sets the selected sitting pose variant emote id.
		void SetSitPoseEmote(uint32 emoteId) { m_sitPoseEmote = emoteId; }

		/// @brief Sets the selected sleeping pose variant emote id.
		void SetSleepPoseEmote(uint32 emoteId) { m_sleepPoseEmote = emoteId; }

		/// @brief Replaces the known spellbook state.
		void SetKnownSpells(const std::vector<uint32>& spellIds);

		/// @brief Sets (or replaces) the value and cap of a trade skill (profession).
		void SetTradeSkill(uint32 skillId, uint16 value, uint16 max);

		/// @brief Gets the state of a trade skill, or nullptr if the skill is not known.
		const TradeSkillData* GetTradeSkill(uint32 skillId) const;

		/// @brief Forgets all trade skills.
		void ClearTradeSkills();

		/// @brief Learns a single spell if it is not already known.
		void LearnSpell(uint32 spellId);

		/// @brief Removes a spell from the known spellbook and clears cooldown state for it.
		void UnlearnSpell(uint32 spellId);

		/// @brief Replaces the visible aura list.
		void SetVisibleAuras(std::vector<AuraState> auras);

		/// @brief Starts or refreshes a cooldown snapshot.
		void SetSpellCooldown(uint32 spellId, GameTime nowMs, GameTime durationMs);

		/// @brief Clears a cooldown snapshot.
		void ClearSpellCooldown(uint32 spellId);

		/// @brief Clears every cooldown snapshot (GM cooldown reset).
		void ClearAllSpellCooldowns();

		/// @brief Updates the mirrored last cast request to a pending state.
		void SetLastCastPending(uint32 spellId, const uint32 targetFlags, uint64 unitTargetGuid, GameTime nowMs);

		/// @brief Updates the mirrored last cast request to a cast-started state.
		void SetLastCastStarted(uint32 spellId, const uint32 targetFlags, uint64 unitTargetGuid, GameTime nowMs);

		/// @brief Updates the mirrored last cast request to a cast-succeeded state.
		void SetLastCastSucceeded(uint32 spellId, const uint32 targetFlags, uint64 unitTargetGuid, GameTime nowMs);

		/// @brief Updates the mirrored last cast request to a failed state.
		void SetLastCastFailed(uint32 spellId, SpellCastResult result, GameTime nowMs);

	private:
		void SetLastCastState(CastState::Status status, uint32 spellId, uint32 targetFlags, uint64 unitTargetGuid, GameTime nowMs);

	private:
		// Identity
		uint64 m_guid = 0;
		ObjectTypeId m_typeId = ObjectTypeId::Object;
		uint32 m_entry = 0;
		std::string m_name;

		// Position & Movement
		Vector3 m_position = Vector3::Zero;
		Radian m_facing = Radian(0.0f);
		MovementInfo m_movementInfo;
		std::vector<Vector3> m_movePath;
		GameTime m_moveStartMs { 0 };
		GameTime m_moveDurationMs { 0 };
		std::array<float, static_cast<size_t>(MovementType::Count)> m_speeds = {};

		// Stats & State
		uint32 m_level = 1;
		uint32 m_health = 0;
		uint32 m_money = 0;
		uint32 m_bankBagSlotCount = 0;
		std::array<uint32, bag_slot_kind::Count_> m_bagSlotCounts {};
		bool m_lootToRealmBags = false;
		uint32 m_xp = 0;
		uint32 m_classId = 0;
		uint32 m_talentPoints = 0;
		uint32 m_availableAttributePoints = 0;
		std::array<int32, MaxAttributes> m_attributes{};
		std::array<uint8, MaxAttributes> m_assignedAttributePoints{};
		float m_attackPower{ 0.0f };
		uint32 m_currentCastSpell = 0;
		GameTime m_currentCastEndMs = 0;
		uint32 m_nextLevelXp = 0;
		float m_vigor = 0.0f;
		float m_maxVigor = 0.0f;
		uint32 m_maxHealth = 0;
		PowerType m_powerType = power_type::Invalid_;
		uint32 m_power = 0;
		uint32 m_maxPower = 0;
		uint32 m_factionTemplate = 0;
		uint32 m_displayId = 0;
		uint32 m_unitFlags = 0;
		uint32 m_npcFlags = 0;
		uint64 m_ownerGuid = 0;
		uint64 m_targetGuid = 0;
		uint32 m_standState = 0;
		uint32 m_moodEmote = 0;
		uint32 m_idlePoseEmote = 0;
		uint32 m_sitPoseEmote = 0;
		uint32 m_sleepPoseEmote = 0;

		// Spellbook & combat runtime state
		std::unordered_set<uint32> m_knownSpells;
		std::map<uint32, TradeSkillData> m_tradeSkills;
		std::vector<AuraState> m_visibleAuras;
		std::map<uint32, CooldownState> m_spellCooldowns;
		CastState m_lastCastState;
	};

}
