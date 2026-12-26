// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "proto_data/project.h"

#include "imgui.h"

namespace mmo
{
	/// @brief Draws a combo box to pick a zone, with a text filter.
	/// @param zones The zones to choose from.
	/// @param label Label of the combo box.
	/// @param zoneId The picked zone, changed on a new pick. 0 = none.
	/// @param filter Filter text, kept by the caller.
	/// @param noneLabel What to show for no zone.
	/// @return true if the pick changed.
	bool DrawZoneCombo(const proto::ZoneManager& zones, const char* label, uint32& zoneId, ImGuiTextFilter& filter, const char* noneLabel);
}
