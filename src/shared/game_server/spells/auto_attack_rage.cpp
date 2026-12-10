// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "auto_attack_rage.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		constexpr float MaxDamageRatio = 3.0f;
		constexpr float OffhandRageFactor = 0.5f;
	}

	float CalculateAutoAttackRage(const float ragePerWeaponSecond, const float weaponSpeedSeconds, const float damageBeforeArmor, const float averageDamage, const bool offhand)
	{
		if (averageDamage <= 0.0f || weaponSpeedSeconds <= 0.0f || ragePerWeaponSecond <= 0.0f)
		{
			return 0.0f;
		}

		const float ratio = std::clamp(damageBeforeArmor / averageDamage, 0.0f, MaxDamageRatio);
		const float rage = ragePerWeaponSecond * weaponSpeedSeconds * ratio;
		return offhand ? rage * OffhandRageFactor : rage;
	}
}
