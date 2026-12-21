// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/group.h"
#include "game/spell.h"
#include "math/vector3.h"

namespace mmo
{
	/// A member of the player's party, as last reported by the realm.
	struct PartyMember
	{
		uint64 guid = 0;
		String name;
		uint8 group = 0;
		bool assistant = false;

		/// Combination of group_member_status flags.
		uint32 status = group_member_status::Offline;

		uint32 level = 1;
		uint32 health = 0;
		uint32 maxHealth = 1;
		uint32 powerType = power_type::Mana;
		uint32 power = 0;
		uint32 maxPower = 1;

		/// Map and position last reported by the realm (sent while the member is not near us).
		/// Only meaningful if hasPosition is set; a spawned member's unit has the live position.
		uint32 mapId = 0;
		Vector3 position;
		bool hasPosition = false;

		/// Whether the member has a known place on the given map in the player's own world. A member
		/// in another shard of the same map cannot be met there and counts as being elsewhere.
		[[nodiscard]] bool IsOnMap(const uint32 map) const
		{
			return hasPosition && mapId == map && (status & group_member_status::OtherShard) == 0;
		}
	};
}
