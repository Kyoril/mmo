// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "editor_windows/editor_window_base.h"
#include "import/fbx_import.h"
#include "editor_host.h"

#include "base/non_copyable.h"
#include "material_graph/material_shader_refresher.h"

#ifdef _WIN32
#	include <Windows.h>
#endif

#include <memory>
#include <string>

#include "imgui_node_editor_internal.inl"
#include "editors/editor_base.h"
#include "import/import_base.h"


struct ImGuiContext;

namespace mmo
{
	namespace proto
	{
		class Project;
	}

	class AsyncDatabase;
	class Configuration;
	
	
	/// This class manages the main window of the application.
	class MainWindow final 
		: public NonCopyable
		, public EditorHost
	{
	public:
		/// Creates the main window.
		/// @param config The editor configuration.
		/// @param project The loaded project.
		/// @param visible Whether the window is shown right away. Unattended command line jobs pass
		///        false, so that the editor window does not pop up over the user's work; Show() makes
		///        it visible later.
		explicit MainWindow(Configuration& config,
			proto::Project& project,
			bool visible = true);
		~MainWindow();

		/// Shows the window if it was created hidden. Does nothing if it is already visible.
		void Show();

		/// Whether the window is visible on screen.
		bool IsVisible() const { return m_visible; }

		/// Draws one frame, as a paint message does. For jobs that measure frames of a hidden window,
		/// which gets no paint messages.
		void DrawFrame();

	private:
		/// Ensures that the window class has been created by creating it if needed.
		static void EnsureWindowClassCreated();

		/// Creates the internal window handle.
		void CreateWindowHandle();

		/// @brief 
		/// @param window 
		void HandleEditorWindow(EditorWindowBase& window);

		void HandleMainMenu();
		void HandleLocalizationMenu();
		void ShowCreatureEditor();
		void HandleToolBar();

		/// Draws a welcome / getting-started panel over the empty central dock node.
		void HandleWelcomeScreen(unsigned int dockspaceId);

		/// Parses one line of the persisted panel-collapse settings (format "PanelName=0|1").
		void ReadPanelCollapseSetting(const char* line);

		/// Writes the persisted panel-collapse settings into the ImGui ini buffer.
		void WritePanelCollapseSettings(struct ImGuiTextBuffer* buffer);

		/// Draws the edge rails that host collapsed side panels.
		/// @param origin Screen-space top-left of the dockable content region.
		/// @param avail Size of the dockable content region (before rail insets).
		/// @param leftWidth Reserved width of the left rail (0 if none).
		/// @param rightWidth Reserved width of the right rail (0 if none).
		/// @param bottomHeight Reserved height of the bottom rail (0 if none).
		void HandleCollapsibleRails(const ImVec2& origin, const ImVec2& avail, float leftWidth, float rightWidth, float bottomHeight);

		void ExportToClient();

		/// Initialize ImGui.
		void InitImGui();

		/// Render ImGui.
		void RenderImGui();

		void ImGuiDefaultDockLayout();

		void ShutdownImGui() const;

		bool OnFileDrop(std::string filename);

		void OnMouseButtonDown(uint32 button, uint16 x, uint16 y);

		void OnMouseButtonUp(uint32 button, uint16 x, uint16 y);

		void OnMouseMoved(uint16 x, uint16 y);
		
		void ApplyDefaultStyle();

	public:
		void AddEditorWindow(std::unique_ptr<EditorWindowBase> editorWindow) override;

		EditorWindowBase* GetWindow(size_t index) const override;

		size_t GetWindowCount() const override { return m_editorWindows.size(); }

		void RemoveEditorWindow(const String& name) override;

		void AddImport(std::unique_ptr<ImportBase> import);

		void AddEditor(std::unique_ptr<EditorBase> editor);
		
	private:
#ifdef _WIN32
		/// Static window message callback procedure. Simply tries to route the message to the
		/// window instance.
		static LRESULT CALLBACK WindowMsgProc(HWND wnd, UINT msg, WPARAM wparam, LPARAM lparam);

		/// Instanced window callback procedure.
		LRESULT CALLBACK MsgProc(HWND wnd, UINT msg, WPARAM wparam, LPARAM lparam);
#endif
        
	public:
		void SetCurrentPath(const Path& selectedPath) override { m_selectedPath = selectedPath; }

		const Path& GetCurrentPath() const override { return m_selectedPath; }
		
		bool OpenAsset(const Path& assetPath) override;

		bool OpenAssetAtWorldLocation(const Path& assetPath, float worldX, float worldZ) override;

		void SetActiveEditorInstance(EditorInstance* instance) override;
		
		void EditorInstanceClosed(EditorInstance& instance) override;

		void ShowAssetCreationContextMenu() override;

		void ShowAssetActionContextMenu(const String& asset) override;

		MaterialShaderRefresher* GetShaderRefresher() override { return m_shaderRefresher.get(); }

		void InvalidateAssetPreview(const String& asset) override;

		void NavigateToAsset(const std::string& assetPath) override;

	private:
		Configuration& m_config;
#ifdef _WIN32
		HWND m_windowHandle;
#endif
		bool m_visible = true;
#if _WIN32
#endif
        
		ImGuiDockNodeFlags m_dockSpaceFlags;
		bool m_applyDefaultLayout = true;
		ImGuiContext* m_imguiContext;
		std::unique_ptr<MaterialShaderRefresher> m_shaderRefresher;
		bool m_fileLoaded;
		std::string m_modelName;
		std::vector<std::unique_ptr<EditorWindowBase>> m_editorWindows;
		std::vector<std::unique_ptr<ImportBase>> m_imports;
		std::vector<std::unique_ptr<EditorBase>> m_editors;
		Path m_selectedPath;
		std::vector<String> m_uninitializedEditorInstances;
		EditorInstance* m_activeEditorInstance { nullptr };
		EditorWindowBase* m_flyoutPanel { nullptr };
		bool m_flyoutResizeActive { false };
		ImFont* m_defaultFont { nullptr };
		ImFont* m_headerFont { nullptr };
		ImFont* m_titleFont { nullptr };

		proto::Project& m_project;
	};
}
