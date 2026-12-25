// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "editors/editor_base.h"

#include <map>

namespace mmo
{
	/// @brief Editor for river templates (.hriv): the river modules a RiverNetwork node lays along a course, their
	///        scatter and the textures of the bed.
	class PcgRiverTemplateEditor final : public EditorBase
	{
	public:
		/// @brief File extension of river templates.
		static constexpr const char* AssetExtension = ".hriv";

		/// @brief Creates the river template editor.
		/// @param host The editor host.
		explicit PcgRiverTemplateEditor(EditorHost& host);

		~PcgRiverTemplateEditor() override = default;

	public:
		/// @copydoc EditorBase::CanLoadAsset
		[[nodiscard]] bool CanLoadAsset(const String& extension) const override;

		/// @copydoc EditorBase::CanCreateAssets
		[[nodiscard]] bool CanCreateAssets() const override { return true; }

		/// @copydoc EditorBase::AddCreationContextMenuItems
		void AddCreationContextMenuItems() override;

	protected:
		/// @copydoc EditorBase::DrawImpl
		void DrawImpl() override;

		/// @copydoc EditorBase::OpenAssetImpl
		std::shared_ptr<EditorInstance> OpenAssetImpl(const Path& asset) override;

		/// @copydoc EditorBase::CloseInstanceImpl
		void CloseInstanceImpl(std::shared_ptr<EditorInstance>& instance) override;

	private:
		/// @brief Writes a template with one plain module named m_templateName into the current asset browser folder and
		///        opens it. Refuses to overwrite an existing file.
		void CreateNewTemplate();

		/// @brief The asset path (forward slashes) a template named m_templateName would be created at.
		[[nodiscard]] String GetNewTemplatePath() const;

	private:
		std::map<Path, std::shared_ptr<EditorInstance>> m_instances;
		bool m_showNameDialog { false };
		String m_templateName;
	};
}
