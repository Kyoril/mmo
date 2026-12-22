// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "loading_tips.h"

#include "shared/client_data/proto_client/loading_tips.pb.h"

namespace mmo
{
	std::vector<const String*> CollectLoadingTips(const proto_client::LoadingTips& tips, const LocaleIndex locale, const uint32 characterLevel)
	{
		std::vector<const String*> general;
		std::vector<const String*> starter;

		for (const auto& tip : tips.entry())
		{
			const String& text = GetLocalizedString(tip.text(), tip.text_loc(), locale);
			if (text.empty())
			{
				continue;
			}

			if (tip.max_level() == 0)
			{
				general.push_back(&text);
			}
			else if (characterLevel > 0 && characterLevel <= tip.max_level())
			{
				starter.push_back(&text);
			}
		}

		return starter.empty() ? general : starter;
	}
}
