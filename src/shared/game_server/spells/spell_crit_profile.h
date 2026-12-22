// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// The caster's part of a critical hit roll. The victim's chance to be crit is not included.
	struct SpellCritProfile
	{
		/// Chance in percent, not clamped: the victim's part is added before the roll.
		float chance;

		/// Factor a critical hit multiplies the amount with.
		float multiplier;
	};
}
