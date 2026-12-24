// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/signal.h"

#include <imgui.h>

#include <chrono>
#include <memory>

#include "editors/editor_instance.h"
#include "deferred_shading/deferred_renderer.h"
#include "scene_graph/scene.h"
#include "scene_graph/axis_display.h"
#include "scene_graph/world_grid.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "editors/color_curve_editor/color_curve_imgui_editor.h"
#include "editors/color_curve_editor/float_curve_imgui_editor.h"

namespace mmo
{
	class ParticleSystemEditor;
	class Camera;
	class Light;
	class SceneNode;

	/// @brief Niagara-inspired multi-emitter particle system editor instance.
	class ParticleSystemEditorInstance final : public EditorInstance
	{
	public:
		explicit ParticleSystemEditorInstance(EditorHost& host, ParticleSystemEditor& editor, Path asset);

		~ParticleSystemEditorInstance() override;

	public:
		void Render();

		void Draw() override;

		void OnMouseButtonDown(uint32 button, uint16 x, uint16 y) override;

		void OnMouseButtonUp(uint32 button, uint16 x, uint16 y) override;

		void OnMouseMoved(uint16 x, uint16 y) override;

		bool Save() override;

	private:
		// Window panels
		void DrawViewport(const String& id);
		void DrawPreviewToolbar();
		void DrawEmitterList(const String& id);
		void DrawEmitterStack(const String& id);

		// Module stack sections (operate on the selected emitter)
		void DrawEmitterModule(EmitterParameters& e);
		void DrawEmissionModule(EmitterParameters& e);
		void DrawSpawnModule(EmitterParameters& e);
		void DrawUpdateModule(EmitterParameters& e);
		void DrawRenderModule(EmitterParameters& e);
		void DrawMaterialPicker(EmitterParameters& e);
		void DrawMeshPicker(EmitterParameters& e);

		// Helpers
		bool LoadParticleSystem();
		void SyncToSystem();
		void MarkDirty() { m_dirty = true; }
		void RestartPreview();
		void ScrubTo(float targetTime);
		void RebuildCurveEditors();

		/// @brief Applies the chosen surroundings (light and ground) to the preview scene.
		void ApplySurroundings();

		/// @brief Adds a plain square surface to the preview scene.
		/// @param name Unique name of the surface.
		/// @param parent The scene node it moves with.
		/// @param size Edge length in world units.
		/// @param position Centre of the surface, relative to the parent.
		/// @param orientation Turns the upward facing surface.
		void CreateSurface(const String& name, SceneNode& parent, float size, const Vector3& position, const Quaternion& orientation);
		EmitterParameters MakeTemplate(int templateId, const char* name) const;

		// Preset library helpers
		void DrawPresetNameDialog();
		void AddEmittersFromPreset(const String& presetPath);
		void ExportBuiltInTemplatesToLibrary();

		[[nodiscard]] EmitterParameters* SelectedEmitter();

	private:
		ParticleSystemEditor& m_editor;
		scoped_connection m_renderConnection;
		ImVec2 m_lastAvailViewportSize;
		Scene m_scene;
		std::unique_ptr<DeferredRenderer> m_deferredRenderer;
		SceneNode* m_cameraAnchor { nullptr };
		SceneNode* m_cameraNode { nullptr };
		Camera* m_camera { nullptr };
		SceneNode* m_systemNode { nullptr };
		ParticleSystem* m_system { nullptr };
		Light* m_sun { nullptr };
		std::unique_ptr<AxisDisplay> m_axisDisplay;
		std::unique_ptr<WorldGrid> m_worldGrid;

		bool m_hovering = false;

		int16 m_lastMouseX { 0 }, m_lastMouseY { 0 };
		bool m_leftButtonPressed { false };
		bool m_rightButtonPressed { false };
		bool m_middleButtonPressed { false };
		bool m_initDockLayout { true };

		// Edited data
		ParticleSystemParameters m_systemParams;
		int m_selectedEmitter { 0 };
		bool m_dirty { false };

		// Preview state
		bool m_isPlaying { true };
		bool m_loopPreview { true };
		float m_simSpeed { 1.0f };
		float m_previewTime { 0.0f };
		bool m_wireFrame { false };
		int m_surroundings { 1 };
		bool m_showGrid { true };
		bool m_animateEmitter { false };
		float m_animTime { 0.0f };
		float m_lastFrameMs { 0.0f };
		std::chrono::high_resolution_clock::time_point m_lastFrameTime;
		bool m_frameTimerInit { false };

		// Curve editors (rebound when the selected emitter changes)
		std::unique_ptr<ColorCurveImGuiEditor> m_colorEditor;
		std::unique_ptr<FloatCurveImGuiEditor> m_sizeEditor;
		int m_curveBoundEmitter { -1 };

		// Preset save dialog state
		bool m_showPresetNameDialog { false };
		String m_presetName;
		bool m_presetSaveWholeSystem { false };
		int m_presetSaveEmitterIndex { -1 };
	};
}
