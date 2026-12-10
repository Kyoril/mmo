// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "weapon_requirement.h"

#include "game/weapon_requirement.h"

#include <optional>

namespace mmo
{
	namespace
	{
		std::optional<EquippedWeapon> ToEquippedWeapon(const proto::ItemEntry* item)
		{
			if (item == nullptr)
			{
				return std::nullopt;
			}

			return EquippedWeapon{ item->itemclass(), item->subclass() };
		}
	}

	bool HasWeaponRequirement(const proto::SpellEntry& spell)
	{
		return GetWeaponRequirement(spell).IsSet();
	}

	bool MeetsWeaponRequirement(const proto::SpellEntry& spell, const proto::ItemEntry* mainHand, const proto::ItemEntry* offHand)
	{
		const std::optional<EquippedWeapon> main = ToEquippedWeapon(mainHand);
		const std::optional<EquippedWeapon> off = ToEquippedWeapon(offHand);
		return MeetsWeaponRequirement(GetWeaponRequirement(spell), main ? &*main : nullptr, off ? &*off : nullptr);
	}
}
