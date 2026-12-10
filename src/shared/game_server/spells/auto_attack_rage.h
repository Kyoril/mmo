// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// Calculates the rage a melee auto-attack hit generates for its attacker. Rage depends on how
	/// the hit compares to what the swinging hand could deal, not on its absolute damage:
	/// ragePerWeaponSecond x weaponSpeedSeconds x (damage / averageDamage), the damage ratio clamped
	/// to [0, 3] and the result halved for off-hand swings. Crits, glancing blows and blocks change
	/// the damage and with it the rage; armor must not, so pass the damage before armor.
	/// @param ragePerWeaponSecond Rage per second of unhasted weapon speed (combat settings).
	/// @param weaponSpeedSeconds The swinging hand's unhasted swing time in seconds.
	/// @param damageBeforeArmor The swing's damage after the combat table, before armor.
	/// @param averageDamage The damage of an average normal hit with the swinging hand.
	/// @param offhand True for off-hand swings, which give half the rage.
	/// @return The rage to grant, never negative.
	float CalculateAutoAttackRage(float ragePerWeaponSecond, float weaponSpeedSeconds, float damageBeforeArmor, float averageDamage, bool offhand);
}
