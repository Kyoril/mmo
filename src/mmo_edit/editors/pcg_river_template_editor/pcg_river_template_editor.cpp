// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "pcg_river_template_editor.h"

#include "pcg_river_template_editor_instance.h"
#include "editor_host.h"
#include "icon_font.h"
#include "assets/asset_registry.h"
#include "editors/pcg_graph_editor/asset_file_name.h"
#include "log/default_log_levels.h"
#include "pcg/river_template.h"

#include <algorithm>

#include <imgui.h>
#include "imgui/misc/cpp/imgui_stdlib.h"

namespace mmo
{
	PcgRiverTemplateEditor::PcgRiverTemplateEditor(EditorHost& host)
		: EditorBase(host)
	{
	}

	bool PcgRiverTemplateEditor::CanLoadAsset(const String& extension) const
	{
		return extension == AssetExtension;
	}

	void PcgRiverTemplateEditor::AddCreationContextMenuItems()
	{
		if (ImGui::MenuItem(ICON_FA_SLIDERS " Create New River Template"))
		{
			m_templateName.clear();
			m_showNameDialog = true;
		}
	}

	void PcgRiverTemplateEditor::DrawImpl()
	{
		if (m_showNameDialog)
		{
			ImGui::OpenPopup("Create New River Template");
			m_showNameDialog = false;
		}

		if (ImGui::BeginPopupModal("Create New River Template", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("Enter a name for the new river template:");

			ImGui::InputText("##field", &m_templateName);
			ImGui::SameLine();
			ImGui::Text("%s", AssetExtension);

			// The name is one file name in the current folder; never overwrite an existing template (rivers may
			// already use it).
			const String nameError = AssetFileNameError(m_templateName);
			const bool exists = nameError.empty() && AssetRegistry::HasFile(GetNewTemplatePath());
			if (!m_templateName.empty() && !nameError.empty())
			{
				ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", nameError.c_str());
			}
			if (exists)
			{
				ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "A file with this name already exists.");
			}

			ImGui::BeginDisabled(!nameError.empty() || exists);
			if (ImGui::Button("Create"))
			{
				CreateNewTemplate();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();

			ImGui::SameLine();

			if (ImGui::Button("Cancel"))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}
	}

	std::shared_ptr<EditorInstance> PcgRiverTemplateEditor::OpenAssetImpl(const Path& asset)
	{
		const auto it = m_instances.find(asset);
		if (it != m_instances.end())
		{
			return it->second;
		}

		const auto instance = m_instances.emplace(asset, std::make_shared<PcgRiverTemplateEditorInstance>(m_host, *this, asset));
		if (!instance.second)
		{
			ELOG("Failed to open river template editor instance");
			return nullptr;
		}

		return instance.first->second;
	}

	void PcgRiverTemplateEditor::CloseInstanceImpl(std::shared_ptr<EditorInstance>& instance)
	{
		std::erase_if(m_instances, [&instance](const auto& item)
		{
			return item.second == instance;
		});
	}

	String PcgRiverTemplateEditor::GetNewTemplatePath() const
	{
		Path assetPath = m_host.GetCurrentPath();
		assetPath /= m_templateName + AssetExtension;

		// The asset registry keys files by forward-slash paths.
		String path = assetPath.string();
		std::replace(path.begin(), path.end(), '\\', '/');
		return path;
	}

	void PcgRiverTemplateEditor::CreateNewTemplate()
	{
		const String nameError = AssetFileNameError(m_templateName);
		if (!nameError.empty())
		{
			ELOG("Invalid river template name '" << m_templateName << "': " << nameError);
			return;
		}

		const String assetPath = GetNewTemplatePath();
		if (AssetRegistry::HasFile(assetPath))
		{
			ELOG("River template " << assetPath << " already exists; not overwriting it");
			return;
		}

		pcg::RiverTemplate river;
		river.name = m_templateName;
		river.modules.emplace_back();
		river.modules.back().name = "run";
		m_templateName.clear();

		const auto file = AssetRegistry::CreateNewFile(assetPath);
		if (!file)
		{
			ELOG("Failed to create new river template " << assetPath);
			return;
		}

		*file << pcg::WriteRiverTemplate(river);
		file->flush();

		ILOG("Created river template " << assetPath);
		m_host.assetImported(m_host.GetCurrentPath());

		OpenAsset(assetPath);
	}
}
