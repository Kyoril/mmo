// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "inventory_lookup.h"

#include "game_bag_c.h"
#include "game_player_c.h"
#include "object_mgr.h"

namespace mmo
{
	uint64 GetItemGuidAtSlot(const GamePlayerC& player, const uint16 absoluteSlot)
	{
		return GetItemGuidAtSlot(player, absoluteSlot, [](const uint64 guid) { return ObjectMgr::Get<GameBagC>(guid); });
	}
}
