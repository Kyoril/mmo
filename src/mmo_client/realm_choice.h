// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <algorithm>
#include <optional>
#include <vector>

namespace mmo
{
	/// Chooses the realm to connect to right after the login, so that the player sees the realm list
	/// only if there is something to choose.
	/// @param realmIds The realms the login server offers.
	/// @param lastRealmId The realm played last, or a negative value for none.
	/// @returns The realm, or nothing if the player has to choose.
	[[nodiscard]] inline std::optional<uint32> ChooseAutoConnectRealm(const std::vector<uint32>& realmIds, const int32 lastRealmId)
	{
		if (lastRealmId >= 0 && std::find(realmIds.begin(), realmIds.end(), static_cast<uint32>(lastRealmId)) != realmIds.end())
		{
			return static_cast<uint32>(lastRealmId);
		}

		return realmIds.size() == 1 ? std::optional(realmIds.front()) : std::nullopt;
	}
}
