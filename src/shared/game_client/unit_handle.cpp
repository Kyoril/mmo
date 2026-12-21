
#include "unit_handle.h"

#include "class_name_localizer.h"
#include "game_aura_c.h"
#include "game_player_c.h"
#include "game_unit_c.h"
#include "base/clock.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "game/spell_negativity.h"
#include "log/default_log_levels.h"
#include "shared/client_data/proto_client/classes.pb.h"
#include "shared/client_data/proto_client/spells.pb.h"

namespace mmo
{
	namespace
	{
		/// Translates a class name from the game data using the active locale's Localization.txt.
		const std::string& LocalizeClassDisplayName(const std::string& className)
		{
			return LocalizeClassName(className, [](const std::string& key)
				{
					return FrameManager::Get().GetLocalization().FindStringById(key);
				});
		}
	}

	AuraHandle::AuraHandle(GameAuraC& aura)
		: WeakHandle(aura, aura.removed)
	{
	}

	AuraHandle::AuraHandle()
	{
	}

	bool AuraHandle::CanExpire() const
	{
		if (!CheckNonNull()) return false;
		return Get()->CanExpire();
	}

	bool AuraHandle::IsExpired() const
	{
		if (!CheckNonNull()) return false;
		return Get()->IsExpired();
	}

	uint32 AuraHandle::GetDuration() const
	{
		if (!CheckNonNull()) return 0;

		if (Get()->CanExpire())
		{
			return Get()->GetExpiration() - GetAsyncTimeMs();
		}

		return 0;
	}

	const proto_client::SpellEntry* AuraHandle::GetSpell() const
	{
		if (!CheckNonNull()) return nullptr;
		return Get()->GetSpell();
	}

	bool AuraHandle::IsNegative() const
	{
		if (!CheckNonNull()) return false;
		
		const auto* spell = Get()->GetSpell();
		if (!spell) return false;

		// Not just the Negative flag: DoTs like Holy Fire carry no flag but still debuff their target
		return IsNegativeAura(*spell, Get()->GetCasterId(), Get()->GetTargetId());
	}

	uint8 AuraHandle::GetStackCount() const
	{
		if (!CheckNonNull()) return 1;
		return Get()->GetStackCount();
	}

	uint64 AuraHandle::GetCasterId() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetCasterId();
	}

	bool AuraHandle::CheckNonNull() const
	{
		if (Get())
		{
			return true;
		}

		ELOG("Expected non-null aura handle!");
		return false;
	}

	UnitHandle::UnitHandle(GameUnitC& unit)
		: WeakHandle(unit, unit.removed)
	{
	}

	UnitHandle::UnitHandle() = default;

	std::string UnitHandle::GetGuidString() const
	{
		return std::to_string(GetGuid());
	}

	uint32 UnitHandle::GetEntry() const
	{
		if (!CheckNonNull()) return 0;
		if (Get()->GetTypeId() == ObjectTypeId::Player) return 0;
		return Get()->Get<uint32>(object_fields::Entry);
	}

	uint64 UnitHandle::GetGuid() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetGuid();
	}

	int32 UnitHandle::GetHealth() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetHealth();
	}

	int32 UnitHandle::GetMaxHealth() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetMaxHealth();
	}

	int32 UnitHandle::GetLevel() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetLevel();
	}

	const char* UnitHandle::GetClass() const
	{
		if (!CheckNonNull()) return nullptr;

		if (Get()->IsPlayer())
		{
			const auto* classEntry = Get()->AsPlayer().GetClass();
			if (!classEntry)
			{
				return nullptr;
			}

			return LocalizeClassDisplayName(classEntry->name()).c_str();
		}

		return nullptr;
	}

	uint32 UnitHandle::GetKnownClassCount() const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		return static_cast<uint32>(Get()->AsPlayer().GetKnownClasses().size());
	}

	const char* UnitHandle::GetKnownClassName(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return nullptr;
		}

		const auto* classEntry = Get()->AsPlayer().GetKnownClassEntry(index);
		if (!classEntry)
		{
			return nullptr;
		}

		return LocalizeClassDisplayName(classEntry->name()).c_str();
	}

	int32 UnitHandle::GetKnownClassLevel(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		if (index >= knownClasses.size())
		{
			return 0;
		}

		return knownClasses[index].classLevel;
	}

	int32 UnitHandle::GetKnownClassMaxLevel(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		return index < knownClasses.size() ? knownClasses[index].maxClassLevel : 0;
	}

	uint32 UnitHandle::GetKnownClassXp(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		return index < knownClasses.size() ? knownClasses[index].classXp : 0;
	}

	uint32 UnitHandle::GetKnownClassXpToNextLevel(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		return index < knownClasses.size() ? knownClasses[index].xpToNextLevel : 0;
	}

	bool UnitHandle::IsKnownClassUnlocked(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return false;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		return index < knownClasses.size() && knownClasses[index].isKnown;
	}

	bool UnitHandle::IsKnownClassActive(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return false;
		}

		const auto& player = Get()->AsPlayer();
		const auto& knownClasses = player.GetKnownClasses();
		if (index >= knownClasses.size())
		{
			return false;
		}

		// Compare against the active class id carried in the KnownClasses packet (kept consistent with
		// the list) rather than the replicated Class field, which may update at a different time.
		return player.GetActiveKnownClassId() == knownClasses[index].classId;
	}

	int32 UnitHandle::GetActiveClassLevel() const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		return static_cast<int32>(Get()->AsPlayer().GetActiveClassLevel());
	}

	uint32 UnitHandle::GetKnownClassChangeSpell(const uint32 index) const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return 0;
		}

		const auto& knownClasses = Get()->AsPlayer().GetKnownClasses();
		if (index >= knownClasses.size())
		{
			return 0;
		}

		return knownClasses[index].changeSpellId;
	}

	const char* UnitHandle::GetGuildName() const
	{
		if (!CheckNonNull() || !Get()->IsPlayer())
		{
			return nullptr;
		}

		return Get()->AsPlayer().GetGuildName().c_str();
	}

	const char* UnitHandle::GetCastSpellName() const
	{
		if (!CheckNonNull())
		{
			return nullptr;
		}

		const UnitCastInfo& cast = Get()->GetCastInfo();
		return cast.IsActive() ? cast.spell->name().c_str() : nullptr;
	}

	float UnitHandle::GetCastProgress() const
	{
		if (!CheckNonNull())
		{
			return 0.0f;
		}

		const UnitCastInfo& cast = Get()->GetCastInfo();
		return cast.IsActive() ? cast.GetProgress(GetAsyncTimeMs()) : 0.0f;
	}

	bool UnitHandle::IsCastInterrupted() const
	{
		if (!CheckNonNull())
		{
			return false;
		}

		return Get()->GetCastInfo().IsInterruptFlashActive(GetAsyncTimeMs());
	}

	int32 UnitHandle::GetPower(const int32 powerType) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetPower(powerType);
	}

	int32 UnitHandle::GetMaxPower(const int32 powerType) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetMaxPower(powerType);
	}

	uint32 UnitHandle::GetAuraCount() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetAuraCount();
	}

	std::shared_ptr<AuraHandle> UnitHandle::GetAura(const uint32 index) const
	{
		if (!CheckNonNull()) return nullptr;

		if (GameAuraC* aura = Get()->GetAura(index))
		{
			return std::make_shared<AuraHandle>(*aura);
		}

		return nullptr;
	}

	const std::string& UnitHandle::GetName() const
	{
		static const std::string s_unnamed = "Unnamed";

		if (!CheckNonNull()) return s_unnamed;
		return Get()->GetName();
	}

	std::string UnitHandle::GetSubtitle() const
	{
		if (!CheckNonNull()) return std::string();
		return Get()->GetSubtitle();
	}

	int32 UnitHandle::GetPowerType() const
	{
		if (!CheckNonNull()) return -1;
		return Get()->GetPowerType();
	}

	float UnitHandle::GetMinDamage() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetMinDamage();
	}

	float UnitHandle::GetMaxDamage() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetMaxDamage();
	}

	uint32 UnitHandle::GetAttackTime() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetAttackTime();
	}

	float UnitHandle::GetAttackPower() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetAttackPower();
	}

	int32 UnitHandle::GetStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetStat(statId);
	}

	int32 UnitHandle::GetPosStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetPosStat(statId);
	}

	int32 UnitHandle::GetNegStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetNegStat(statId);
	}

	int32 UnitHandle::GetArmor() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetArmor();
	}

	float UnitHandle::GetSpellDamage() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetSpellDamage();
	}

	float UnitHandle::GetSpellHealing() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetSpellHealing();
	}

	float UnitHandle::GetSpellCritChance() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetSpellCritChance();
	}

	float UnitHandle::GetMeleeCritChance() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetMeleeCritChance();
	}

	float UnitHandle::GetManaRegen() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetManaRegen();
	}

	float UnitHandle::GetManaRegenCasting() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetManaRegenCasting();
	}

	float UnitHandle::GetArmorReductionFactor() const
	{
		if (!CheckNonNull()) return 0.0f;
		return Get()->GetArmorReductionFactor();
	}

	int32 UnitHandle::GetAvailableAttributePoints() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetAvailableAttributePoints();
	}

	int32 UnitHandle::GetTalentPoints() const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetTalentPoints();
	}

	bool UnitHandle::IsAlive() const
	{
		if (!CheckNonNull()) return false;
		return Get()->IsAlive();
	}

	bool UnitHandle::IsInCutscene() const
	{
		if (!CheckNonNull()) return false;
		return Get()->IsInCutscene();
	}

	bool UnitHandle::IsFriendly() const
	{
		if (!CheckNonNull()) return false;
		return Get()->IsFriendly();
	}

	bool UnitHandle::IsElite() const
	{
		return CheckNonNull() && Get()->IsElite();
	}

	bool UnitHandle::IsHostile() const
	{
		if (!CheckNonNull()) return false;
		return Get()->IsHostile();
	}

	const char* UnitHandle::GetType() const
	{
		if (!CheckNonNull()) return nullptr;

		static const char* s_unitTypeStrings[] = {
			"CREATURE",
			"PLAYER"
		};

		if (Get()->IsPlayer())
		{
			return s_unitTypeStrings[1];
		}

		return s_unitTypeStrings[0];
	}

	int32 UnitHandle::GetHealthFromStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetHealthFromStat(statId);
	}

	int32 UnitHandle::GetManaFromStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetManaFromStat(statId);
	}

	int32 UnitHandle::GetAttackPowerFromStat(int32 statId) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetAttackPowerFromStat(statId);
	}

	uint8 UnitHandle::GetAttributeCost(uint32 attribute) const
	{
		if (!CheckNonNull()) return 0;
		return Get()->GetAttributeCost(attribute);
	}

	bool UnitHandle::HasProficiency(const uint32 proficiency) const
	{
		// No requirement?
		if (proficiency == 0)
		{
			return true;
		}

		if (!CheckNonNull())
		{
			return false;
		}

		// In the new data-driven system, we check if the unit has the proficiency ID
		return Get()->HasProficiency(proficiency);
	}

	bool UnitHandle::operator==(const UnitHandle& other) const
	{
		// If the guids are equal it should be the same object
		return other.GetGuid() == GetGuid();
	}

	bool UnitHandle::CheckNonNull() const
	{
		if (Get())
		{
			return true;
		}

		ELOG("Expected non-null unit handle!");
		return false;
	}
}
