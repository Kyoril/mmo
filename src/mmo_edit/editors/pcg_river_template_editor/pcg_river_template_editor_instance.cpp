// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "pcg_river_template_editor_instance.h"

#include "pcg_river_template_editor.h"

#include "assets/asset_registry.h"
#include "editors/pcg_graph_editor/setting_widgets.h"
#include "icon_font.h"
#include "log/default_log_levels.h"
#include "scene_graph/mesh_manager.h"

#include <imgui.h>
#include "imgui/misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

namespace mmo
{
	namespace
	{
		const ImVec4 s_errorColor(1.0f, 0.35f, 0.35f, 1.0f);

		/// Half width and depth of the river the cross section is drawn for.
		constexpr float s_exampleHalfWidth = 9.0f;
		constexpr float s_exampleDepth = 3.0f;

		void DrawHelp(const char* text)
		{
			if (text != nullptr && *text != 0 && ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", text);
			}
		}

		void DrawHeading(const char* text)
		{
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::TextUnformatted(text);
		}

		/// Drag speed that covers a range in a comfortable distance.
		float DragSpeed(const float min, const float max)
		{
			return std::clamp((max - min) * 0.002f, 0.002f, 0.5f);
		}

		template <typename T>
		void DrawNumbers(T& target, const std::vector<pcg::RiverNumberField<T>>& fields)
		{
			for (const pcg::RiverNumberField<T>& field : fields)
			{
				ImGui::DragFloat(field.name, &(target.*field.field), DragSpeed(field.min, field.max), field.min, field.max, "%.3g", ImGuiSliderFlags_AlwaysClamp);
				DrawHelp(field.description);
			}
		}

		template <typename T>
		void DrawRanges(T& target, const std::vector<pcg::RiverRangeField<T>>& fields)
		{
			for (const pcg::RiverRangeField<T>& field : fields)
			{
				pcg::RiverRange& range = target.*field.field;
				ImGui::DragFloatRange2(field.name, &range.min, &range.max, DragSpeed(field.min, field.max), field.min, field.max, "%.3g", nullptr, ImGuiSliderFlags_AlwaysClamp);
				DrawHelp(field.description);
			}
		}

		bool DrawAsset(const char* label, String& value, const String& extensions)
		{
			pcg::graph::AttributeValue edited = value;
			if (DrawAttributeValueWidget(label, edited, pcg::graph::AttributeType::String, {}, 0.0f, 0.0f, extensions.empty() ? String() : "asset:" + extensions))
			{
				if (const String* text = std::get_if<String>(&edited))
				{
					value = *text;
					return true;
				}
			}
			return false;
		}

		template <typename T>
		void DrawTexts(T& target, const std::vector<pcg::RiverTextField<T>>& fields)
		{
			for (const pcg::RiverTextField<T>& field : fields)
			{
				DrawAsset(field.name, target.*field.field, field.extensions);
				DrawHelp(field.description);
			}
		}

		/// A name none of the items has yet: `base`, `base 2`, `base 3`, ...
		template <typename T>
		String UniqueName(const std::vector<T>& items, const String& base)
		{
			String name = base;
			for (int suffix = 2; std::any_of(items.begin(), items.end(), [&name](const T& item) { return item.name == name; }); ++suffix)
			{
				name = base + " " + std::to_string(suffix);
			}
			return name;
		}

		/// Buttons to reorder, copy and remove item `index`. Returns true if the list changed (stop drawing its items).
		template <typename T>
		bool DrawItemButtons(std::vector<T>& items, const size_t index, const size_t least)
		{
			ImGui::BeginDisabled(index == 0);
			const bool up = ImGui::SmallButton("Up");
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(index + 1 >= items.size());
			const bool down = ImGui::SmallButton("Down");
			ImGui::EndDisabled();
			ImGui::SameLine();
			const bool copy = ImGui::SmallButton("Duplicate");
			ImGui::SameLine();
			ImGui::BeginDisabled(items.size() <= least);
			const bool remove = ImGui::SmallButton(ICON_FA_TRASH);
			ImGui::EndDisabled();

			if (up)
			{
				std::swap(items[index], items[index - 1]);
			}
			else if (down)
			{
				std::swap(items[index], items[index + 1]);
			}
			else if (copy)
			{
				T item = items[index];
				item.name = UniqueName(items, item.name);
				items.insert(items.begin() + static_cast<std::ptrdiff_t>(index) + 1, std::move(item));
			}
			else if (remove)
			{
				items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
			}
			return up || down || copy || remove;
		}
	}

	PcgRiverTemplateEditorInstance::PcgRiverTemplateEditorInstance(EditorHost& host, PcgRiverTemplateEditor& editor, Path asset)
		: EditorInstance(host, std::move(asset))
		, m_editor(editor)
	{
		LoadFromFile();
	}

	String PcgRiverTemplateEditorInstance::GetNormalizedAssetPath() const
	{
		String path = GetAssetPath().string();
		std::replace(path.begin(), path.end(), '\\', '/');
		return path;
	}

	void PcgRiverTemplateEditorInstance::LoadFromFile()
	{
		const String path = GetNormalizedAssetPath();
		const std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(path);
		if (!file)
		{
			m_loadError = "Unable to open " + path;
			ELOG("River template editor: " << m_loadError);
			return;
		}

		const String text((std::istreambuf_iterator<char>(*file)), std::istreambuf_iterator<char>());
		String error;
		if (!pcg::ReadRiverTemplate(text, m_template, error))
		{
			m_loadError = path + " is not a valid river template: " + error;
			ELOG("River template editor: " << m_loadError);
			return;
		}
		m_savedText = pcg::WriteRiverTemplate(m_template);
	}

	bool PcgRiverTemplateEditorInstance::HasUnsavedChanges() const
	{
		return m_loadError.empty() && pcg::WriteRiverTemplate(m_template) != m_savedText;
	}

	void PcgRiverTemplateEditorInstance::Draw()
	{
		ImGui::PushID(GetAssetPath().string().c_str());
		if (!m_loadError.empty())
		{
			ImGui::TextColored(s_errorColor, "%s", m_loadError.c_str());
			ImGui::TextWrapped("The file is left untouched; saving is disabled.");
			ImGui::PopID();
			return;
		}

		String problem;
		if (!pcg::CheckRiverTemplate(m_template, problem))
		{
			ImGui::TextColored(s_errorColor, "%s", problem.c_str());
		}

		ImGui::BeginChild("modules", ImVec2(230.0f, 0.0f), true);
		DrawModuleList();
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("details", ImVec2(0.0f, 0.0f), true);
		ImGui::PushItemWidth(std::max(160.0f, ImGui::GetContentRegionAvail().x * 0.45f));
		if (m_selected >= 0 && m_selected < static_cast<int>(m_template.modules.size()))
		{
			ImGui::PushID(m_selected);
			DrawModule(m_template.modules[static_cast<size_t>(m_selected)]);
			ImGui::PopID();
		}
		else
		{
			ImGui::InputText("name", &m_template.name);
			DrawNumbers(m_template, pcg::RiverTemplateNumbers());
			DrawHeading("Textures and materials");
			DrawTexts(m_template, pcg::RiverTemplateTexts());
			DrawHeading("Scatter in every module");
			DrawScatterList(m_template.scatter);
		}
		ImGui::PopItemWidth();
		ImGui::EndChild();

		const bool dirty = HasUnsavedChanges();
		if (dirty && !m_wasDirty)
		{
			m_editor.modified();
		}
		m_wasDirty = dirty;
		ImGui::PopID();
	}

	void PcgRiverTemplateEditorInstance::DrawModuleList()
	{
		if (ImGui::Selectable("The whole river", m_selected < 0))
		{
			m_selected = -1;
		}
		DrawHeading("Modules");
		for (size_t i = 0; i < m_template.modules.size(); ++i)
		{
			ImGui::PushID(static_cast<int>(i));
			const bool selected = m_selected == static_cast<int>(i);
			if (ImGui::Selectable(m_template.modules[i].name.empty() ? "(no name)" : m_template.modules[i].name.c_str(), selected))
			{
				m_selected = static_cast<int>(i);
			}
			if (selected && DrawItemButtons(m_template.modules, i, 1))
			{
				m_selected = std::min(m_selected, static_cast<int>(m_template.modules.size()) - 1);
				ImGui::PopID();
				break;
			}
			ImGui::PopID();
		}
		if (ImGui::Button(ICON_FA_PLUS " Add module"))
		{
			pcg::RiverModule module;
			module.name = UniqueName(m_template.modules, "module");
			m_template.modules.push_back(std::move(module));
			m_selected = static_cast<int>(m_template.modules.size()) - 1;
		}
	}

	void PcgRiverTemplateEditorInstance::DrawModule(pcg::RiverModule& module)
	{
		ImGui::InputText("name", &module.name);
		DrawCrossSection(module);

		ImGui::TextUnformatted("Laid in:");
		ImGui::SameLine();
		bool any = module.places == pcg::river_place::Any;
		if (ImGui::Checkbox("everywhere", &any) && any)
		{
			module.places = pcg::river_place::Any;
		}
		for (const auto& [name, flag] : pcg::RiverPlaceNames())
		{
			ImGui::SameLine();
			bool set = (module.places & flag) != 0;
			if (ImGui::Checkbox(name, &set))
			{
				module.places = static_cast<uint8>(set ? module.places | flag : module.places & ~flag);
			}
		}

		DrawHeading("Bed");
		DrawNumbers(module, pcg::RiverModuleNumbers());
		DrawRanges(module, pcg::RiverModuleRanges());
		DrawTexts(module, pcg::RiverModuleTexts());
		DrawHeading("Scatter");
		DrawScatterList(module.scatter);
	}

	void PcgRiverTemplateEditorInstance::DrawCrossSection(const pcg::RiverModule& module) const
	{
		const ImVec2 size(ImGui::GetContentRegionAvail().x, 130.0f);
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("section", size);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(28, 30, 34, 255));

		// Same scale both ways, with the banks in view.
		const float halfWidth = s_exampleHalfWidth * module.width;
		const float depth = s_exampleDepth * module.depth;
		const float scale = std::min(size.x / (2.0f * halfWidth + 8.0f), (size.y - 24.0f) / (depth + 1.2f));
		const float middle = origin.x + size.x * 0.5f;
		const float water = origin.y + 12.0f + 0.8f * scale;
		const auto bed = [this, &module, halfWidth, depth](const float across)
		{
			const float u = across / halfWidth;
			if (std::fabs(u) >= 1.0f)
			{
				return -std::min(0.8f, (std::fabs(across) - halfWidth) * m_template.bankSlope * module.bank);
			}
			const float shifted = u < module.shift ? (u - module.shift) / (1.0f + module.shift) : (u - module.shift) / (1.0f - module.shift);
			float down = depth * (1.0f - std::pow(std::fabs(shifted), module.shape));
			down -= depth * module.bar * std::exp(-9.0f * u * u);
			return std::max(0.0f, std::min(down, (halfWidth - std::fabs(across)) * m_template.shoreSlope * 2.0f));
		};
		// The columns touch: smoothed edges would show as stripes between them.
		const ImDrawListFlags flags = draw->Flags;
		draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
		constexpr int steps = 96;
		const float reach = halfWidth + 4.0f;
		for (int i = 0; i < steps; ++i)
		{
			const float a = -reach + 2.0f * reach * static_cast<float>(i) / steps;
			const float b = -reach + 2.0f * reach * static_cast<float>(i + 1) / steps;
			const ImVec2 left(middle + a * scale, water + bed(a) * scale);
			const ImVec2 right(middle + b * scale, water + bed(b) * scale);
			const float bottom = origin.y + size.y;
			if (std::fabs(a) < halfWidth || std::fabs(b) < halfWidth)
			{
				draw->AddQuadFilled(ImVec2(left.x, water), ImVec2(right.x, water), right, left, IM_COL32(60, 120, 135, 150));
			}
			draw->AddQuadFilled(left, right, ImVec2(right.x, bottom), ImVec2(left.x, bottom), IM_COL32(94, 84, 66, 255));
		}
		draw->Flags = flags;
		ImGui::TextDisabled("Example: %.0f m wide, %.1f m deep (roughness, ridges and mounds not shown)", 2.0f * halfWidth, depth);
	}

	void PcgRiverTemplateEditorInstance::DrawScatterList(std::vector<pcg::RiverScatter>& rules)
	{
		for (size_t i = 0; i < rules.size(); ++i)
		{
			ImGui::PushID(static_cast<int>(i));
			pcg::RiverScatter& rule = rules[i];
			const bool open = ImGui::TreeNodeEx("rule", ImGuiTreeNodeFlags_Framed, "%s", rule.name.empty() ? "(no name)" : rule.name.c_str());
			if (open)
			{
				const bool changed = DrawItemButtons(rules, i, 0);
				if (changed)
				{
					ImGui::TreePop();
					ImGui::PopID();
					break;
				}
				ImGui::InputText("name", &rule.name);
				DrawMeshes(rule);
				ImGui::Checkbox("foliage", &rule.foliage);
				DrawHelp("Foliage instances (many, without collision). Off: map entities.");
				if (!rule.foliage)
				{
					ImGui::SameLine();
					ImGui::Checkbox("collides", &rule.collides);
				}
				DrawTexts(rule, pcg::RiverScatterTexts());
				DrawNumbers(rule, pcg::RiverScatterNumbers());
				DrawRanges(rule, pcg::RiverScatterRanges());
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (ImGui::Button(ICON_FA_PLUS " Add scatter rule"))
		{
			pcg::RiverScatter rule;
			rule.name = UniqueName(rules, "scatter");
			rule.meshes.emplace_back();
			rules.push_back(std::move(rule));
		}
	}

	void PcgRiverTemplateEditorInstance::DrawMeshes(pcg::RiverScatter& rule)
	{
		for (size_t i = 0; i < rule.meshes.size(); ++i)
		{
			ImGui::PushID(static_cast<int>(i));
			pcg::RiverMesh& mesh = rule.meshes[i];
			if (DrawAsset("mesh", mesh.asset, ".hmsh") && !mesh.asset.empty())
			{
				if (const MeshPtr loaded = MeshManager::Get().Load(mesh.asset))
				{
					mesh.height = std::max(0.01f, loaded->GetBounds().max.y);
				}
			}
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragFloat("weight", &mesh.weight, 0.02f, 0.0f, 100.0f, "%.3g", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragFloat("height", &mesh.height, 0.01f, 0.01f, 100.0f, "%.3g", ImGuiSliderFlags_AlwaysClamp);
			DrawHelp("Height above the pivot at scale 1 (m). Measured when a mesh is picked.");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragFloat("radius", &mesh.radius, 0.01f, 0.0f, 100.0f, "%.3g", ImGuiSliderFlags_AlwaysClamp);
			DrawHelp("Reach around the pivot at scale 1 (m), for groups of stones: they then keep off edges of the bed where their rim would hang in the water. 0: not checked.");
			ImGui::SameLine();
			ImGui::BeginDisabled(rule.meshes.size() <= 1);
			const bool remove = ImGui::SmallButton(ICON_FA_TRASH);
			ImGui::EndDisabled();
			ImGui::PopID();
			if (remove)
			{
				rule.meshes.erase(rule.meshes.begin() + static_cast<std::ptrdiff_t>(i));
				break;
			}
		}
		if (ImGui::SmallButton(ICON_FA_PLUS " Add mesh"))
		{
			rule.meshes.emplace_back();
		}
	}

	bool PcgRiverTemplateEditorInstance::Save()
	{
		const String path = GetNormalizedAssetPath();
		if (!m_loadError.empty())
		{
			// Never overwrite a file this editor could not read: it would lose its content.
			ELOG("Not saving river template " << path << ": it could not be loaded (" << m_loadError << ")");
			return false;
		}

		String problem;
		if (!pcg::CheckRiverTemplate(m_template, problem))
		{
			ELOG("Not saving river template " << path << ": " << problem);
			return false;
		}

		const std::unique_ptr<std::ostream> stream = AssetRegistry::CreateNewFile(path);
		if (!stream)
		{
			ELOG("Failed to save river template " << path << ": unable to open file for writing");
			return false;
		}

		const String text = pcg::WriteRiverTemplate(m_template);
		*stream << text;
		stream->flush();
		m_savedText = text;
		m_wasDirty = false;
		m_editor.saved();
		ILOG("Saved river template " << path);
		return true;
	}
}
