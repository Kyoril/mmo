// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/localization.h"
#include "base/typedefs.h"

#include <vector>

namespace mmo
{
	namespace proto_client
	{
		class LoadingTips;
	}

	/// @brief Collects the texts the loading screen may pick from.
	/// @details A character within the level range of any starter tip only gets starter tips: they explain the
	///	         very next step in the world, where a random hint about groups or talents would be out of place.
	///	         Everyone else gets the general tips.
	/// @param tips The tip table. The returned pointers point into it.
	/// @param locale The client's locale. Tips without text in it (or base text) are left out.
	/// @param characterLevel Level of the character entering the world, 0 if none is entering.
	std::vector<const String*> CollectLoadingTips(const proto_client::LoadingTips& tips, LocaleIndex locale, uint32 characterLevel);
}
