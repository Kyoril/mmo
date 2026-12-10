// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "weapon_requirement.h"

namespace mmo
{
	namespace
	{
		constexpr uint32 ItemClassWeapon = 1;
		constexpr uint32 ItemClassArmor = 2;

		bool RequiresOffhandWeapon(const proto::SpellEntry& spell)
		{
			return spell.attributes_size() > 1 &&
				(spell.attributes(1) & spell_attributes_b::RequiresOffhandWeapon) != 0;
		}

		bool ItemMatches(const proto::SpellEntry& spell, const proto::ItemEntry* item)
		{
			if (item == nullptr)
			{
				return false;
			}

			if (item->itemclass() != static_cast<uint32>(spell.itemclass()))
			{
				return false;
			}

			if (spell.itemsubclassmask() != 0)
			{
				if (item->subclass() > 31 || (spell.itemsubclassmask() & (1u << item->subclass())) == 0)
				{
					return false;
				}
			}

			return true;
		}
	}

	bool HasWeaponRequirement(const proto::SpellEntry& spell)
	{
		return spell.itemclass() != 0 || RequiresOffhandWeapon(spell);
	}

	bool MeetsWeaponRequirement(const proto::SpellEntry& spell, const proto::ItemEntry* mainHand, const proto::ItemEntry* offHand)
	{
		if (RequiresOffhandWeapon(spell) && (offHand == nullptr || offHand->itemclass() != ItemClassWeapon))
		{
			return false;
		}

		switch (spell.itemclass())
		{
		case 0:
			return true;
		case ItemClassWeapon:
			return ItemMatches(spell, mainHand);
		case ItemClassArmor:
			return ItemMatches(spell, offHand);
		default:
			return ItemMatches(spell, mainHand);
		}
	}
}
