// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "localized_names.h"

#include "class_name_localizer.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"

namespace mmo
{
	namespace
	{
		/// Looks a key up in the active locale's Localization.txt.
		const std::string* FindTranslation(const std::string& key)
		{
			return FrameManager::Get().GetLocalization().FindStringById(key);
		}
	}

	const std::string& LocalizeClassDisplayName(const std::string& className)
	{
		return LocalizeClassName(className, &FindTranslation);
	}

	const std::string& LocalizeRaceDisplayName(const std::string& raceName)
	{
		return LocalizeRaceName(raceName, &FindTranslation);
	}
}
