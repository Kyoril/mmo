// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "object_display_editor_window.h"
#include "editor_imgui_helpers.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui/misc/cpp/imgui_stdlib.h>

#include "asset_picker_widget.h"
#include "assets/asset_registry.h"
#include "graphics/texture_mgr.h"
#include "log/default_log_levels.h"
#include "scene_graph/light_math.h"

#include <algorithm>

namespace mmo
{
	ObjectDisplayEditorWindow::ObjectDisplayEditorWindow(const String& name, proto::Project& project, EditorHost& host)
		: EditorEntryWindowBase(project, project.objectDisplays, name)
		, m_host(host)
	{
		EditorWindowBase::SetVisible(false);

		m_hasToolbarButton = false;
		m_toolbarButtonText = "Object Displays";
	}

	void ObjectDisplayEditorWindow::OnNewEntry(EntryType& entry)
	{
		EditorEntryWindowBase::OnNewEntry(entry);


	}

	void ObjectDisplayEditorWindow::DrawDetailsImpl(EntryType& currentEntry)
	{
		if (DrawPrimaryButton("Duplicate Display Data", ImVec2(180.0f, 0.0f)))
		{
			proto::ObjectDisplayEntry* copied = m_project.objectDisplays.add();
			const uint32 newId = copied->id();
			copied->CopyFrom(currentEntry);
			copied->set_id(newId);
		}
		ImGui::SameLine();
		DrawHelpMarker("Creates a full copy of this object display with a new id");

#define SLIDER_UNSIGNED_PROP(name, label, datasize, min, max) \
	{ \
		const char* format = "%d"; \
		uint##datasize value = currentEntry.name(); \
		if (ImGui::InputScalar(label, ImGuiDataType_U##datasize, &value, nullptr, nullptr)) \
		{ \
			if (value >= min && value <= max) \
				currentEntry.set_##name(value); \
		} \
	}
#define SLIDER_UNSIGNED_SUB_PROP(sub, name, label, datasize, min, max) \
	{ \
		const char* format = "%d"; \
		uint##datasize value = currentEntry.sub.name(); \
		if (ImGui::InputScalar(label, ImGuiDataType_U##datasize, &value, nullptr, nullptr)) \
		{ \
			if (value >= min && value <= max) \
				currentEntry.sub.set_##name(value); \
		} \
	}
#define CHECKBOX_BOOL_PROP(name, label) \
	{ \
		bool value = currentEntry.name(); \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			currentEntry.set_##name(value); \
		} \
	}
#define CHECKBOX_FLAG_PROP(property, label, flags) \
	{ \
		bool value = (currentEntry.property() & static_cast<uint32>(flags)) != 0; \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			if (value) \
				currentEntry.set_##property(currentEntry.property() | static_cast<uint32>(flags)); \
			else \
				currentEntry.set_##property(currentEntry.property() & ~static_cast<uint32>(flags)); \
		} \
	}
#define CHECKBOX_ATTR_PROP(index, label, flags) \
	{ \
		bool value = (currentEntry.attributes(index) & static_cast<uint32>(flags)) != 0; \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			if (value) \
				currentEntry.mutable_attributes()->Set(index, currentEntry.attributes(index) | static_cast<uint32>(flags)); \
			else \
				currentEntry.mutable_attributes()->Set(index, currentEntry.attributes(index) & ~static_cast<uint32>(flags)); \
		} \
	}
#define SLIDER_FLOAT_PROP(name, label, min, max) \
	{ \
		const char* format = "%.2f"; \
		float value = currentEntry.name(); \
		if (ImGui::InputScalar(label, ImGuiDataType_Float, &value, nullptr, nullptr)) \
		{ \
			if (value >= min && value <= max) \
				currentEntry.set_##name(value); \
		} \
	}
#define SLIDER_UINT32_PROP(name, label, min, max) SLIDER_UNSIGNED_PROP(name, label, 32, min, max)
#define SLIDER_UINT64_PROP(name, label, min, max) SLIDER_UNSIGNED_PROP(name, label, 64, min, max)

		if (const auto section = ScopedEditorSection("Basic", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::BeginTable("table", 2, ImGuiTableFlags_None))
			{
				if (ImGui::TableNextColumn())
				{
					ImGui::InputText("Name", currentEntry.mutable_name());
				}

				if (ImGui::TableNextColumn())
				{
					ImGui::BeginDisabled(true);
					String idString = std::to_string(currentEntry.id());
					ImGui::InputText("ID", &idString);
					ImGui::EndDisabled();
				}

				ImGui::EndTable();
			}
		}

		if (const auto section = ScopedEditorSection("Appearance", ImGuiTreeNodeFlags_DefaultOpen))
		{
			static const auto& meshExtensions = asset_extensions::Meshes;
			String filename = currentEntry.filename();
			if (AssetPickerWidget::Draw("Mesh", filename, meshExtensions, nullptr, nullptr, 48.0f))
			{
				currentEntry.set_filename(filename);
			}

			// Check if file exists
			if (!currentEntry.filename().empty() && !AssetRegistry::HasFile(currentEntry.filename()))
			{
				// Draw warning text that the file does not exist!
				ImGui::TextColored(ImVec4(1, 0, 0, 1), "File does not exist!");
			}
		}

		if (const auto section = ScopedEditorSection("Light", ImGuiTreeNodeFlags_DefaultOpen))
		{
			bool hasLight = currentEntry.has_light();
			if (ImGui::Checkbox("Gives Light", &hasLight))
			{
				if (hasLight)
				{
					currentEntry.mutable_light();
				}
				else
				{
					currentEntry.clear_light();
				}
			}
			ImGui::SameLine();
			DrawHelpMarker("A point light that comes with this display. A glowing material alone does not light its surroundings.");

			if (currentEntry.has_light())
			{
				proto::ObjectDisplayLight& light = *currentEntry.mutable_light();

				float color[3] = { light.r(), light.g(), light.b() };
				if (ImGui::ColorEdit3("Color", color))
				{
					light.set_r(color[0]);
					light.set_g(color[1]);
					light.set_b(color[2]);
				}

				float intensity = light.intensity();
				if (ImGui::DragFloat("Intensity", &intensity, 0.1f, 0.0f, 20.0f))
				{
					light.set_intensity(std::max(intensity, 0.0f));
				}

				float range = light.range();
				if (ImGui::DragFloat("Range", &range, 0.5f, 0.1f, 100.0f))
				{
					light.set_range(std::max(range, 0.1f));
				}

				float offset[3] = { light.x(), light.y(), light.z() };
				if (ImGui::DragFloat3("Offset", offset, 0.05f))
				{
					light.set_x(offset[0]);
					light.set_y(offset[1]);
					light.set_z(offset[2]);
				}
				ImGui::SameLine();
				DrawHelpMarker("Where the light sits, in the space of the mesh");

				float flicker = light.flicker();
				if (ImGui::SliderFloat("Flicker", &flicker, 0.0f, 1.0f))
				{
					light.set_flicker(std::clamp(flicker, 0.0f, 1.0f));
				}

				float fogScattering = light.fog_scattering();
				if (ImGui::DragFloat("Fog Scattering", &fogScattering, 0.05f, 0.0f, light_math::MaxFogScattering, "%.2f"))
				{
					light.set_fog_scattering(std::clamp(fogScattering, 0.0f, light_math::MaxFogScattering));
				}
			}
		}

		if (const auto section = ScopedEditorSection("Effect", ImGuiTreeNodeFlags_DefaultOpen))
		{
			char particleSystem[256] = {};
			currentEntry.effect().particle_system().copy(particleSystem, sizeof(particleSystem) - 1);
			if (ImGui::InputText("Particle System", particleSystem, sizeof(particleSystem)))
			{
				if (particleSystem[0] != 0)
				{
					currentEntry.mutable_effect()->set_particle_system(particleSystem);
				}
				else
				{
					currentEntry.clear_effect();
				}
			}
			ImGui::SameLine();
			DrawHelpMarker("A particle effect (.hpar) that comes with this display, such as the flame of a brazier. Empty = none.");

			if (currentEntry.has_effect())
			{
				proto::ObjectDisplayEffect& effect = *currentEntry.mutable_effect();

				float offset[3] = { effect.x(), effect.y(), effect.z() };
				if (ImGui::DragFloat3("Effect Offset", offset, 0.05f))
				{
					effect.set_x(offset[0]);
					effect.set_y(offset[1]);
					effect.set_z(offset[2]);
				}
			}
		}
	}
}
