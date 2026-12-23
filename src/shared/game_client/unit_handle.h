#pragma once

#include "base/weak_handle.h"
#include "base/typedefs.h"

namespace mmo
{
	namespace proto_client
	{
		class SpellEntry;
	}

	class GameUnitC;
	class GameAuraC;

	namespace proficiency_type
	{
		enum Type
		{
			Weapon = 0,
			Armor = 1
		};
	}

	class AuraHandle final : public WeakHandle<GameAuraC>
	{
	public:
		explicit AuraHandle(GameAuraC& aura);
		explicit AuraHandle();
		~AuraHandle() override = default;

	public:
		[[nodiscard]] bool CanExpire() const;

		[[nodiscard]] bool IsExpired() const;

		[[nodiscard]] uint32 GetDuration() const;

		[[nodiscard]] const proto_client::SpellEntry* GetSpell() const;

		[[nodiscard]] bool IsNegative() const;

		[[nodiscard]] uint8 GetStackCount() const;

		/// Gets the GUID of the unit that cast the spell creating this aura.
		[[nodiscard]] uint64 GetCasterId() const;

	private:
		[[nodiscard]] bool CheckNonNull() const;
	};

	class UnitHandle : public WeakHandle<GameUnitC>
	{
	public:
		explicit UnitHandle(GameUnitC& unit);
		explicit UnitHandle();
		virtual ~UnitHandle() override = default;

	public:
		[[nodiscard]] virtual uint64 GetGuid() const;

		/// Gets the creature template entry of the unit (0 for players or an invalid handle).
		[[nodiscard]] uint32 GetEntry() const;

		/// Gets the unit guid as a decimal string. Script numbers are doubles and cannot hold every guid.
		[[nodiscard]] std::string GetGuidString() const;
		[[nodiscard]] virtual int32 GetHealth() const;
		[[nodiscard]] virtual int32 GetMaxHealth() const;
		[[nodiscard]] virtual int32 GetLevel() const;
		[[nodiscard]] virtual const char* GetClass() const;

		/// Number of configured classes in the player's class overview. 0 for non-players.
		[[nodiscard]] virtual uint32 GetKnownClassCount() const;

		/// Localized/display name of the known class at the given index, or nullptr if out of range.
		[[nodiscard]] virtual const char* GetKnownClassName(uint32 index) const;

		/// Per-class level of the known class at the given index, or 0 if out of range.
		[[nodiscard]] virtual int32 GetKnownClassLevel(uint32 index) const;

		/// Maximum configured rank of the class at the given index, or 0 if out of range.
		[[nodiscard]] virtual int32 GetKnownClassMaxLevel(uint32 index) const;

		/// Current class experience of the class at the given index, or 0 if unavailable.
		[[nodiscard]] virtual uint32 GetKnownClassXp(uint32 index) const;

		/// Experience required for the class's next rank, or 0 at the cap / if unavailable.
		[[nodiscard]] virtual uint32 GetKnownClassXpToNextLevel(uint32 index) const;

		/// True if the character has unlocked the class at the given index.
		[[nodiscard]] virtual bool IsKnownClassUnlocked(uint32 index) const;

		/// True if the known class at the given index is the character's currently active class.
		[[nodiscard]] virtual bool IsKnownClassActive(uint32 index) const;

		/// The class-change spell id for the known class at the given index (0 if none / out of
		/// range). Casting it switches the active class to that class.
		[[nodiscard]] virtual uint32 GetKnownClassChangeSpell(uint32 index) const;

		/// Class level of the unit's currently ACTIVE class (defaults to 1 for players, 0 for
		/// non-player units).
		[[nodiscard]] virtual int32 GetActiveClassLevel() const;

		/// Gets the unit's guild name when the unit is a player.
		/// @return The guild name, an empty string for a guildless player, or nullptr for a non-player.
		[[nodiscard]] virtual const char* GetGuildName() const;

		[[nodiscard]] virtual int32 GetPower(int32 powerType) const;
		[[nodiscard]] virtual int32 GetMaxPower(int32 powerType) const;
		[[nodiscard]] virtual uint32 GetAuraCount() const;
		[[nodiscard]] virtual std::shared_ptr<AuraHandle> GetAura(uint32 index) const;
		[[nodiscard]] virtual const std::string& GetName() const;

		/// Gets the subtitle line of the unit's creature entry, as in "<General Goods>".
		/// @return The bracketed subname, or an empty string when the unit has no subname.
		[[nodiscard]] virtual std::string GetSubtitle() const;
		[[nodiscard]] virtual int32 GetPowerType() const;
		[[nodiscard]] virtual float GetMinDamage() const;
		[[nodiscard]] virtual float GetMaxDamage() const;
		[[nodiscard]] virtual uint32 GetAttackTime() const;
		[[nodiscard]] virtual float GetAttackPower() const;
		[[nodiscard]] virtual float GetSpellDamage() const;
		[[nodiscard]] virtual float GetSpellHealing() const;
		[[nodiscard]] virtual float GetSpellCritChance() const;
		[[nodiscard]] virtual float GetMeleeCritChance() const;
		[[nodiscard]] virtual float GetManaRegen() const;
		[[nodiscard]] virtual float GetManaRegenCasting() const;
		[[nodiscard]] virtual int32 GetStat(int32 statId) const;
		[[nodiscard]] virtual int32 GetPosStat(int32 statId) const;
		[[nodiscard]] virtual int32 GetNegStat(int32 statId) const;
		[[nodiscard]] virtual int32 GetArmor() const;
		[[nodiscard]] virtual float GetArmorReductionFactor() const;
		[[nodiscard]] virtual int32 GetAvailableAttributePoints() const;
		[[nodiscard]] virtual int32 GetTalentPoints() const;
		[[nodiscard]] virtual bool IsAlive() const;

		/// Whether the player behind the unit watches a cutscene.
		[[nodiscard]] virtual bool IsInCutscene() const;
		[[nodiscard]] virtual bool IsFriendly() const;
		[[nodiscard]] virtual bool IsHostile() const;
		/// Whether this unit displays the elite crest.
		[[nodiscard]] bool IsElite() const;
		[[nodiscard]] virtual const char* GetType() const;

		/// Gets what an attribute currently adds to one of the values it feeds, see GameUnitC::GetAttributeEffect.
		[[nodiscard]] virtual float GetAttributeEffect(uint32 attributeId, const std::string& effect) const;
		[[nodiscard]] virtual uint8 GetAttributeCost(uint32 attribute) const;

		/// Gets the points the player assigned to an attribute, see GameUnitC::GetAssignedAttributePoints.
		[[nodiscard]] virtual int32 GetAssignedAttributePoints(uint32 attribute) const;

		/**
		 * @brief Checks if the unit has a specific proficiency.
		 * @param proficiency The proficiency ID to check for.
		 * @return True if the unit has the proficiency, false otherwise.
		 */
		[[nodiscard]] virtual bool HasProficiency(uint32 proficiency) const;

		/// Gets the name of the spell the unit is casting or channeling right now.
		/// @return The spell name, or nullptr while the unit casts nothing.
		[[nodiscard]] const char* GetCastSpellName() const;

		/// Gets the fill fraction of the unit's cast bar: casts fill 0 -> 1, channels drain 1 -> 0.
		/// @return The fraction in [0, 1], or 0 while the unit casts nothing.
		[[nodiscard]] float GetCastProgress() const;

		/// Whether the unit's last cast failed so recently that "Interrupted" should still be shown.
		[[nodiscard]] bool IsCastInterrupted() const;

		[[nodiscard]] bool operator==(const UnitHandle & other) const;

	private:
		[[nodiscard]] bool CheckNonNull() const;
	};
}
