// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/signal.h"
#include "world_model_selectables.h"
#include "panels/world_model_groups_panel.h"
#include "panels/world_model_hierarchy_panel.h"

#include <imgui.h>
#include <asio/io_service.hpp>
#include <set>

#include "selected_map_entity.h"
#include "paging/world_page_loader.h"
#include "base/id_generator.h"
#include "editors/editor_instance.h"
#include "graphics/render_texture.h"
#include "scene_graph/scene.h"
#include "scene_graph/mesh_serializer.h"
#include "scene_graph/world_grid.h"
#include "scene_graph/world_model.h"
#include "transform_widget.h"
#include "selection.h"
#include "deferred_shading/deferred_renderer.h"

namespace mmo
{
	class WorldModelEditor;
	class Entity;
	class Camera;
	class SceneNode;
	class Light;

	/// @brief Edit modes for the world model editor.
	enum class WorldModelEditMode
	{
		/// @brief Default mode - select and transform groups.
		Select,
		/// @brief Mode for editing portals between groups.
		Portal,
		/// @brief Mode for placing doodads within groups.
		Doodad,
		/// @brief Mode for placing lights within groups.
		Light,
		/// @brief Mode for defining collision geometry.
		Collision,
		/// @brief Mode for editing mesh references within groups.
		MeshEdit
	};

	/// @brief User data structure stored on mesh ref entities for raycast identification.
	struct MeshRefEntityData
	{
		int32 groupIndex { -1 };
		size_t meshRefIndex { 0 };
	};

	/// @brief User data structure stored on light icon entities for raycast identification.
	struct LightEntityData
	{
		size_t lightIndex { 0 };
	};

	/// @brief Represents visualization of a single mesh reference within a group.
	struct MeshRefVisualization
	{
		SceneNode* node { nullptr };
		Entity* entity { nullptr };
		MeshPtr mesh { nullptr };
		size_t meshRefIndex { 0 };
		bool visible { true };
	};

	/// @brief Represents a group visualization in the editor.
	struct GroupVisualization
	{
		SceneNode* node { nullptr };
		ManualRenderObject* boundingBoxRenderable { nullptr };
		
		/// @brief Renderables for containment volume visualizations.
		std::vector<ManualRenderObject*> containmentVolumeRenderables;
		
		// Legacy geometry (for old-style embedded geometry)
		Entity* meshEntity { nullptr };
		MeshPtr mesh { nullptr };
		
		// Mesh references (new style)
		std::vector<MeshRefVisualization> meshRefVisualizations;
		
		bool visible { true };
	};

	/// @brief Represents visualization of a child WMO reference.
	struct ChildWMOVisualization
	{
		SceneNode* node { nullptr };
		std::vector<Entity*> entities;

		/// @brief Live instance of the referenced world model, attached to node. Nested child
		///        references of that model are instantiated by the instance itself.
		std::shared_ptr<WorldModelInstance> instance;
		size_t childRefIndex { 0 };
		bool visible { true };
	};

	/// @brief Represents a portal visualization in the editor.
	struct PortalVisualization
	{
		SceneNode* node { nullptr };
		ManualRenderObject* renderable { nullptr };
		int32 groupA { -1 };
		int32 groupB { -1 };
	};

	/// @brief Represents a light visualization in the editor.
	struct LightVisualization
	{
		SceneNode* node { nullptr };
		Light* light { nullptr };
		ManualRenderObject* iconRenderable { nullptr };
		Entity* iconEntity { nullptr };
		ManualRenderObject* rangeRenderable { nullptr };
	};

	/// @brief Editor instance for editing world model objects (WMO-like structures).
	/// 
	/// World model objects are complex structures that can contain multiple groups (rooms),
	/// portals connecting groups for visibility culling, doodads, lights, and fog volumes.
	class WorldModelEditorInstance final : public EditorInstance, public ChunkReader
	{

	public:
		/// @brief Constructs the world model editor instance.
		/// @param host The editor host.
		/// @param editor The parent editor.
		/// @param asset The asset path to edit.
		explicit WorldModelEditorInstance(EditorHost& host, WorldModelEditor& editor, Path asset);

		/// @brief Destroys the world model editor instance.
		~WorldModelEditorInstance() override;

	public:
		/// @brief Renders the actual 3d viewport content.
		void Render();

		/// @copydoc EditorInstance::Draw
		void Draw() override;
		
		/// @copydoc EditorInstance::OnMouseButtonDown
		void OnMouseButtonDown(uint32 button, uint16 x, uint16 y) override;

		/// @copydoc EditorInstance::OnMouseButtonUp
		void OnMouseButtonUp(uint32 button, uint16 x, uint16 y) override;

		/// @copydoc EditorInstance::OnMouseMoved
		void OnMouseMoved(uint16 x, uint16 y) override;

		/// @copydoc EditorInstance::Save
		bool Save() override;

		/// @brief Derives the room volumes of a world model file and fixes its mislinked portals, then
		/// saves it. Used by the unattended `mmo_edit --derive-rooms <asset>` job.
		/// @param assetPath The world model's asset path.
		/// @return True if the file was loaded and saved.
		static bool DeriveRoomsInFile(const String& assetPath);

	private:
		/// @brief Updates the debug AABB visualization.
		void UpdateDebugAABB(const AABB& aabb);

		/// @brief Performs entity selection raycast.
		void PerformEntitySelectionRaycast(float viewportX, float viewportY);

		/// @brief Performs accurate ray-mesh intersection using triangle tests.
		/// @param ray The ray in world space.
		/// @param entity The entity to test against.
		/// @param outDistance The distance to the closest hit point (if any).
		/// @return True if the ray intersects the mesh geometry, false otherwise.
		bool IntersectMeshGeometry(const Ray& ray, Entity* entity, float& outDistance) const;

		/// @brief Creates a map entity from a mesh.
		void CreateMapEntity(const String& assetName, const Vector3& position, const Quaternion& orientation, const Vector3& scale);

		/// @brief Called when a map entity is removed.
		void OnMapEntityRemoved(MapEntity& entity);

		/// @brief Creates a new group in the world model.
		/// @param name The name of the group.
		/// @param flags The group flags.
		/// @return Pointer to the created group.
		WorldModelGroup* CreateGroup(const String& name, uint32 flags = 0);

		/// @brief Removes a group from the world model.
		/// @param groupIndex The index of the group to remove.
		void RemoveGroup(size_t groupIndex);

		/// @brief Creates a portal between two groups.
		/// @param groupA First group index.
		/// @param groupB Second group index.
		/// @param vertices Portal vertices.
		void CreatePortal(int32 groupA, int32 groupB, const std::vector<Vector3>& vertices);

		/// @brief Removes a portal from the world model.
		/// @param portalIndex The index of the portal to remove.
		void RemovePortal(size_t portalIndex);

		/// @brief Updates the group connections for a portal.
		/// @param portalIndex The index of the portal.
		/// @param oldGroupA The old group A index (-1 if none).
		/// @param newGroupA The new group A index (-1 if none).
		/// @param newGroupB The new group B index (-1 if none).
		void UpdatePortalGroupConnection(int32 portalIndex, int32 oldGroupA, int32 newGroupA, int32 newGroupB);

		/// @brief Creates a light in the world model.
		/// @param groupIndex The group to add the light to (currently unused).
		/// @param position The light position.
		/// @param color The light color.
		/// @param intensity The light intensity.
		/// @param type The type of light (Point or Spot).
		void CreateLight(int32 groupIndex, const Vector3& position, uint32 color, float intensity, WorldModelLight::LightType type);

		/// @brief Removes a light from the world model.
		/// @param lightIndex The index of the light to remove.
		void RemoveLight(size_t lightIndex);

		/// @brief Creates a doodad set.
		/// @param name The name of the set.
		/// @return Index of the created set.
		uint32 CreateDoodadSet(const String& name);

		/// @brief Adds a doodad to the current set.
		/// @param setIndex The set index.
		/// @param meshPath The mesh path.
		/// @param position The position.
		/// @param rotation The rotation.
		/// @param scale The scale.
		void AddDoodad(uint32 setIndex, const String& meshPath, const Vector3& position, const Quaternion& rotation, float scale);

		/// @brief Generates a unique name for a mesh reference within a group.
		/// @param group The group to check for existing names.
		/// @param baseName The base name to use (without suffix).
		/// @return A unique name with numeric suffix if necessary.
		String GenerateUniqueMeshRefName(const WorldModelGroup& group, const String& baseName);

		/// @brief Generates a unique name for a child WMO reference.
		/// @param baseName The base name to use (without suffix).
		/// @return A unique name with numeric suffix if necessary.
		String GenerateUniqueChildWMOName(const String& baseName);

		/// @brief Adds a mesh reference to a group.
		/// @param groupIndex The group index.
		/// @param meshPath The path to the mesh file.
		/// @param position Local position within the group.
		/// @param rotation Local rotation within the group.
		/// @param scale Local scale.
		/// @param name Optional name for the mesh reference.
		void AddMeshRefToGroup(int32 groupIndex, const String& meshPath, 
			const Vector3& position = Vector3::Zero,
			const Quaternion& rotation = Quaternion::Identity,
			const Vector3& scale = Vector3::UnitScale,
			const String& name = "");

		/// @brief Removes a mesh reference from a group.
		/// @param groupIndex The group index.
		/// @param meshRefIndex The mesh reference index within the group.
		void RemoveMeshRefFromGroup(int32 groupIndex, size_t meshRefIndex);

		/// @brief Removes multiple mesh references from a group.
		/// @param groupIndex The group index.
		/// @param meshRefIndices The set of mesh reference indices to remove.
		void RemoveMultipleMeshRefsFromGroup(int32 groupIndex, const std::set<size_t>& meshRefIndices);

		/// @brief Moves mesh references from one group to another.
		/// @param sourceGroupIndex The source group index.
		/// @param targetGroupIndex The target group index.
		/// @param meshRefIndices The set of mesh reference indices to move.
		void MoveMeshRefsToGroup(int32 sourceGroupIndex, int32 targetGroupIndex, const std::set<size_t>& meshRefIndices);

		/// @brief Adds a child WMO reference.
		/// @param wmoPath The path to the child WMO file.
		/// @param position Position of the child WMO.
		/// @param rotation Rotation of the child WMO.
		/// @param scale Scale of the child WMO.
		/// @param name Optional name for the child reference.
		void AddChildWMO(const String& wmoPath,
			const Vector3& position = Vector3::Zero,
			const Quaternion& rotation = Quaternion::Identity,
			const Vector3& scale = Vector3::UnitScale,
			const String& name = "");

		/// @brief Removes a child WMO reference.
		/// @param childIndex The index of the child WMO to remove.
		void RemoveChildWMO(size_t childIndex);

		/// @brief Updates visualization for all groups.
		void UpdateGroupVisualizations();

		/// @brief Updates containment volume visualizations for a group.
		/// @param groupIndex The group index.
		void UpdateContainmentVolumeVisualizations(int32 groupIndex);

		/// @brief Draws the volumes of all areas anew.
		void UpdateAreaVisualization();

		/// @brief Draws the list of areas (zones inside the world model) in the settings panel.
		void DrawAreasSection();

		/// @brief Updates visualization for mesh references in a group.
		/// @param groupIndex The group index.
		void UpdateMeshRefVisualizations(size_t groupIndex);

		/// @brief Updates visualization for all child WMOs.
		void UpdateChildWMOVisualizations();

		/// @brief Updates visualization for all portals.
		void UpdatePortalVisualizations();

		/// @brief Replaces containment volumes with ones derived from the walkable pieces (see
		/// DeriveRoomVolumes in scene_graph/world_model_rooms.h) and reports the result.
		/// @param groupIndex The group to derive, or -1 for every group.
		void DeriveContainmentVolumes(int32 groupIndex);

		/// @brief Checks every portal's links against the rooms on its sides and reports the result.
		/// @param fix Whether to relink mislinked portals.
		void CheckPortalLinks(bool fix);

		/// @brief Draws the rooms section of the world model settings panel.
		void DrawRoomsSection();

		/// @brief Updates visibility of portal visualizations based on m_showPortals.
		void UpdatePortalVisibility();

		/// @brief Updates visualization for all lights.
		void UpdateLightVisualizations();

		/// @brief Updates the range visualization for the selected light.
		void UpdateSelectedLightVisualization();

		/// @brief Updates visibility of light markers based on m_showLightMarkers.
		void UpdateLightMarkerVisibility();

		/// @brief Updates group visibility based on portal culling from camera position.
		void UpdatePortalCullingPreview();

		/// @brief Draws the mesh references panel UI for a group.
		/// @param groupIndex The group index.
		void DrawMeshRefsPanel(int32 groupIndex);

		/// @brief Draws the child WMOs panel UI.
		void DrawChildWMOsPanel();

		/// @brief Draws the fog panel UI.
		void DrawFogPanel();

		/// @brief Draws the toolbar.
		void DrawToolbar();

	private:
		/// @brief Reads the version chunk.
		bool ReadMVERChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		/// @brief Reads the mesh names chunk.
		bool ReadMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		/// @brief Reads an entity chunk.
		bool ReadEntityChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		/// @copydoc ChunkReader::OnReadFinished
		bool OnReadFinished() override;

	private:
		WorldModelEditor& m_editor;
		scoped_connection m_renderConnection;
		ImVec2 m_lastAvailViewportSize;
		RenderTexturePtr m_viewportRT;
		bool m_wireFrame;
		Scene m_scene;
		SceneNode* m_cameraAnchor { nullptr };
		SceneNode* m_cameraNode { nullptr };
		SceneNode* m_lightNode { nullptr };
		Light* m_mainLight { nullptr };
		Entity* m_entity { nullptr };
		Camera* m_camera { nullptr };
		std::unique_ptr<WorldGrid> m_worldGrid;
		int16 m_lastMouseX { 0 }, m_lastMouseY { 0 };
		bool m_leftButtonPressed { false };
		bool m_rightButtonPressed { false };
		bool m_initDockLayout { true };
		MeshPtr m_mesh;
		MeshEntry m_entry { };
		Vector3 m_cameraVelocity{};
		bool m_hovering{ false };

		bool m_gridSnap { true };
		float m_translateSnapSizes[7] = { 0.1f, 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 4.0f };
		float m_rotateSnapSizes[6] = { 1.0f, 5.0f, 10.0f, 15.0f, 45.0f, 90.0f };
		int m_currentTranslateSnapSize { 3 };
		int m_currentRotateSnapSize { 3 };

		std::unique_ptr<RaySceneQuery> m_raySceneQuery;
			
		Selection m_selection;
		std::unique_ptr<TransformWidget> m_transformWidget;

		ManualRenderObject* m_debugBoundingBox;

		float m_cameraSpeed { 20.0f };
		IdGenerator<uint64> m_objectIdGenerator { 1 };

		std::vector<std::unique_ptr<MapEntity>> m_mapEntities;
		ImVec2 m_lastContentRectMin{};

		Light* m_sunLight{ nullptr };

		/// @brief The deferred renderer for proper lighting support.
		std::unique_ptr<DeferredRenderer> m_deferredRenderer;

		std::vector<String> m_meshNames;
		Vector3 m_brushPosition{};

		// World model specific members
		WorldModelPtr m_worldModel;
		WorldModelEditMode m_editMode { WorldModelEditMode::Select };
		int32 m_selectedGroupIndex { -1 };
		int32 m_selectedPortalIndex { -1 };
		int32 m_selectedLightIndex { -1 };
		int32 m_selectedDoodadSetIndex { 0 };

		std::vector<GroupVisualization> m_groupVisualizations;
		std::vector<PortalVisualization> m_portalVisualizations;
		std::vector<LightVisualization> m_lightVisualizations;
		uint32 m_meshCounter { 0 };

		/// @brief Lines around the volumes of the areas, or nullptr if there are none.
		ManualRenderObject* m_areaRenderable { nullptr };

		bool m_showGroupBounds { true };
		bool m_showPortals { true };
		bool m_showLights { true };
		bool m_showAreas { true };
		bool m_showLightMarkers { true };
		bool m_showDoodads { true };
		bool m_previewPortalCulling { false };
		bool m_freezePortalCulling { false };
		int32 m_lastCameraGroupIndex { -1 };
		String m_portalCullingDebugInfo;

		/// @brief One line of the last room volume or portal link report.
		struct RoomsReportLine
		{
			String text;
			bool warning { false };
		};

		/// @brief Result of the last DeriveContainmentVolumes or CheckPortalLinks run, shown in the settings panel.
		std::vector<RoomsReportLine> m_roomsReport;

		/// @brief Whether the last portal link check found portals it could relink.
		bool m_portalLinksFixable { false };

		// Portal creation state
		bool m_creatingPortal { false };
		int32 m_portalSourceGroup { -1 };
		int32 m_portalTargetGroup { -1 };
		std::vector<Vector3> m_portalVertices;

		// New group dialog state  (kept for backward compatibility, use m_groupsPanelState for new code)
		bool m_showNewGroupDialog { false };
		char m_newGroupName[256] { "" };
		uint32 m_newGroupFlags { 0 };

		// UI panel state
		GroupsPanelState m_groupsPanelState;
		HierarchyPanelState m_hierarchyPanelState;

		// Assign mesh dialog state
		bool m_showAssignMeshDialog { false };
		char m_assignMeshPath[512] { "" };

		// Child WMO visualizations
		std::vector<ChildWMOVisualization> m_childWMOVisualizations;
		
		// Mesh editing state
		int32 m_selectedMeshRefIndex { -1 };
		std::set<size_t> m_selectedMeshRefIndices;  // For multi-selection
		int32 m_selectedChildWMOIndex { -1 };
		std::set<size_t> m_selectedChildWMOIndices;  // For multi-selection
		bool m_showMoveMeshDialog { false };
		int32 m_moveMeshTargetGroup { -1 };
		
		// Add mesh ref dialog state
		bool m_showAddMeshRefDialog { false };
		char m_addMeshRefPath[512] { "" };
		char m_addMeshRefName[256] { "" };
		
		// Add child WMO dialog state
		bool m_showAddChildWMODialog { false };
		char m_addChildWMOPath[512] { "" };
		char m_addChildWMOName[256] { "" };

		// Search filters
		char m_meshRefSearchFilter[256] { "" };
		char m_childWMOSearchFilter[256] { "" };

		/// @brief Storage for mesh ref entity identification data.
		std::vector<std::unique_ptr<MeshRefEntityData>> m_meshRefEntityData;

		/// @brief Storage for light entity identification data.
		std::vector<std::unique_ptr<LightEntityData>> m_lightEntityData;
	};
}
