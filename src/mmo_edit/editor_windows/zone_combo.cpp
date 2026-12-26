// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "zone_combo.h"

namespace mmo
{
	bool DrawZoneCombo(const proto::ZoneManager& zones, const char* label, uint32& zoneId, ImGuiTextFilter& filter, const char* noneLabel)
	{
		const proto::ZoneEntry* current = zones.getById(zoneId);
		const char* preview = zoneId == 0 ? noneLabel : (current ? current->name().c_str() : "(Unknown zone)");

		bool changed = false;
		if (ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest))
		{
			if (!ImGui::IsAnyItemActive() && !ImGui::IsMouseClicked(0))
			{
				ImGui::SetKeyboardFocusHere(0);
			}

			filter.Draw("##zone_filter", -1.0f);

			if (ImGui::Selectable(noneLabel, zoneId == 0))
			{
				changed = zoneId != 0;
				zoneId = 0;
				filter.Clear();
				ImGui::CloseCurrentPopup();
			}

			if (ImGui::BeginChild("##zone_scroll_area", ImVec2(0, 300)))
			{
				for (const auto& zone : zones.getTemplates().entry())
				{
					if (filter.IsActive() && !filter.PassFilter(zone.name().c_str()))
					{
						continue;
					}

					ImGui::PushID(static_cast<int>(zone.id()));
					if (ImGui::Selectable(zone.name().c_str(), zone.id() == zoneId))
					{
						changed = zoneId != zone.id();
						zoneId = zone.id();
						filter.Clear();
						ImGui::CloseCurrentPopup();
					}
					ImGui::PopID();
				}
			}
			ImGui::EndChild();

			ImGui::EndCombo();
		}

		return changed;
	}
}
