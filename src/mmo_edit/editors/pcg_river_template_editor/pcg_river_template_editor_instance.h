// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "editors/editor_instance.h"

#include "pcg/river_template.h"

namespace mmo
{
	class PcgRiverTemplateEditor;

	/// @brief Editor instance for one river template (.hriv): its river modules (bed shape, places, scatter), the scatter
	///        that runs through all of them, banks and textures. The number fields come from the tables in
	///        pcg/river_template.h, so a new field shows up here on its own. A small cross section shows the bed of the
	///        selected module. Graph instances read a saved template again on their next rebuild.
	class PcgRiverTemplateEditorInstance final : public EditorInstance
	{
	public:
		/// @brief Opens a river template for editing.
		/// @param host The editor host.
		/// @param editor The owning editor (its modified / saved signals are raised).
		/// @param asset The asset path of the template.
		explicit PcgRiverTemplateEditorInstance(EditorHost& host, PcgRiverTemplateEditor& editor, Path asset);

		~PcgRiverTemplateEditorInstance() override = default;

	public:
		/// @copydoc EditorInstance::Draw
		void Draw() override;

		/// @brief Writes the template to its file. Refuses to save a template that would not load again, or when the
		///        file could not be read.
		/// @copydoc EditorInstance::Save
		bool Save() override;

		/// @brief Whether the template differs from what was loaded or last saved.
		[[nodiscard]] bool HasUnsavedChanges() const;

	private:
		void LoadFromFile();

		/// @brief The list of modules on the left: select, add, duplicate, move, remove.
		void DrawModuleList();

		/// @brief The fields of a module.
		void DrawModule(pcg::RiverModule& module);

		/// @brief The bed of a module across the river, at an example width and depth.
		void DrawCrossSection(const pcg::RiverModule& module) const;

		/// @brief A list of scatter rules with their fields.
		/// @param rules The rules.
		void DrawScatterList(std::vector<pcg::RiverScatter>& rules);

		/// @brief The meshes of a scatter rule. A newly picked mesh gets its height measured.
		void DrawMeshes(pcg::RiverScatter& rule);

		/// @brief The asset path with forward slashes.
		[[nodiscard]] String GetNormalizedAssetPath() const;

	private:
		PcgRiverTemplateEditor& m_editor;
		pcg::RiverTemplate m_template;

		/// @brief Set when the file could not be read or parsed; editing and saving are disabled then.
		String m_loadError;

		/// @brief The text of the template as loaded or last saved.
		String m_savedText;
		bool m_wasDirty { false };

		/// @brief Selected entry of the module list; -1 = the template itself.
		int m_selected { -1 };
	};
}
