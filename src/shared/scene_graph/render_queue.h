// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <map>
#include <memory>
#include <vector>

#include "math/aabb.h"
#include "renderable.h"
#include "base/signal.h"
#include "base/typedefs.h"
#include "queued_renderable_visitor.h"

namespace mmo
{
	class Pass;
	class MovableObject;
	class Camera;
	struct PortalInteriorView;

	/// @brief Debug aid that keeps chosen kinds of objects out of rendering, to measure what each
	///        kind costs. Matched against MovableObject::GetMovableType ("Tile", "TerrainBatch",
	///        "FoliageChunk", "InstancedFoliageChunk", "Entity", "WorldModelBatch", ...).
	/// @remark Main thread only. Empty lists (the default) cost a single empty() check per object.
	struct RenderDebugFilter
	{
		/// Types skipped when building the camera view (G-Buffer, forward) queues.
		static std::vector<String> hiddenInView;

		/// Types skipped when rendering shadow maps.
		static std::vector<String> hiddenInShadows;

		/// @brief Returns whether the given type is in the given list.
		[[nodiscard]] static bool Contains(const std::vector<String>& list, const String& type);

		/// @brief Parses a comma separated type list.
		[[nodiscard]] static std::vector<String> Parse(const String& commaSeparated);
	};


	enum RenderQueueGroupId
	{
        /// Use this queue for objects which must be rendered first e.g. backgrounds
		Background = 0,
		
        /// First queue (after backgrounds), used for skies if rendered first
		SkiesEarly = 5,

		/// Cloud layers drawn over the early sky, before any world geometry
		SkiesClouds = 6,
		WorldGeometry1 = 25,
		
		/// The default render queue
		Main = 50,

		/// Terrain renders after Main so the depth buffer already contains
		/// buildings and other occluders, enabling GPU occlusion culling.
		TerrainGeometry = 55,

		/// Opaque geometry that is fading in or out (see MovableObject::SetOpacity): it is mixed with
		/// what has been drawn before.
		Fading = 59,

		/// Forward-rendered transparent objects (particles, ribbon trails, water surfaces).
		/// Everything in this group and above is skipped during the GBuffer/ShadowMap passes
		/// and rendered in a separate forward pass after deferred lighting.
		Transparent = 60,
		
        /// Penultimate queue (before overlays), used for skies if rendered last
		SkiesLate = 95,
		
        /// Use this queue for objects which must be rendered last e.g. overlays
		Overlay = 100,
		
		/// Final possible render queue, don't exceed this
		Max = 105
	};

	class QueuedRenderableCollection
	{
	public:
		explicit QueuedRenderableCollection(uint32 groupId)
			: m_groupId(groupId)
		{
		}

		enum OrganizationMode
		{
			/// Group by pass
			PassGroup = 1,
			/// Sort descending camera distance
			SortDescending = 2,
			/// Sort ascending camera distance
			///	overlaps with descending since both use same sort
			SortAscending = 6,
			/// Group by material to reduce state changes
			GroupByMaterial = 8
		};
		
		void AddRenderable(Renderable& rend);

		void Clear();

		/// @brief Sorts renderables by material to reduce state changes during rendering.
		/// Only sorts if the collection has more than minRenderablesForSorting items.
		/// @param minRenderablesForSorting The minimum number of renderables before sorting is applied
		void SortByMaterial(size_t minRenderablesForSorting = 8);

		/// @brief Sorts renderables from far to near, as blending needs it.
		/// @details Renderables at the same distance keep the order in which they were added: the emitters of an effect
		///          lie on top of each other the way they were authored.
		/// @param camera The camera that views them.
		void SortByDepth(const Camera& camera);

		void AcceptVisitor(QueuedRenderableVisitor& visitor) const;

		[[nodiscard]] uint32 GetGroupId() const { return m_groupId; }

		/// @brief Gets the number of renderables in this collection.
		[[nodiscard]] size_t GetRenderableCount() const { return m_renderables.size(); }

		/// @brief Gets the queued renderables in draw order.
		[[nodiscard]] const std::vector<Renderable*>& GetRenderables() const { return m_renderables; }

	protected:
		uint32 m_groupId;
		std::vector<Renderable*> m_renderables;

		/// @brief A renderable with the keys it is sorted by, looked up once instead of per comparison.
		struct SortEntry
		{
			const MaterialInterface* material { nullptr };
			const void* geometry { nullptr };
			/// Place in shared buffers, see Renderable::GetJoinableIndices.
			size_t order { 0 };
			Renderable* renderable { nullptr };
		};

		/// @brief Scratch storage of SortByMaterial, kept to reuse its capacity.
		std::vector<SortEntry> m_sortEntries;

		/// @brief Scratch storage of SortByDepth, kept to reuse its capacity.
		std::vector<std::pair<float, Renderable*>> m_depthEntries;

		/// @brief Whether m_renderables is in sorted order already. Several passes draw one queue.
		bool m_sorted { false };
	};

	class RenderPriorityGroup
	{
	public:
		explicit RenderPriorityGroup(const uint32 groupId)
			: m_solidCollection(groupId)
			, m_groupId(groupId)
		{
		}

	public:
		void AddRenderable(Renderable& renderable);

		void Clear();

		/// @brief Sorts solid renderables by material to reduce GPU state changes.
		/// Only sorts if the collection has more than minRenderablesForSorting items.
		/// @param minRenderablesForSorting The minimum number of renderables before sorting is applied (default: 8)
		void SortSolidsByMaterial(size_t minRenderablesForSorting = 8);

		/// @copydoc QueuedRenderableCollection::SortByDepth
		void SortSolidsByDepth(const Camera& camera);

		[[nodiscard]] const QueuedRenderableCollection& GetSolids() const { return m_solidCollection; }

		[[nodiscard]] uint32 GetGroupId() const { return m_groupId; }

	private:
		void AddSolidRenderable(Renderable& renderable);

	private:
		QueuedRenderableCollection m_solidCollection;
		uint32 m_groupId;
	};

	class RenderQueue;

	class RenderQueueGroup
	{
    public:
        typedef std::map<uint16, std::unique_ptr<RenderPriorityGroup>, std::less<> > PriorityMap;

	public:
		explicit RenderQueueGroup(RenderQueue& queue, uint32 groupId);

	public:
        void Clear();

		void AddRenderable(Renderable& renderable, uint16 priority);

		/// @brief Adds a surface whose material samples the scene colour copy (water).
		/// @details Such a surface paints the opaque scene behind it into its own pixels, so it has
		///          to be drawn before everything else in its group, whatever the priorities: drawn
		///          after a particle it would paint over the particle.
		void AddSceneColorSampler(Renderable& renderable);

		/// @brief Gets the surfaces added by AddSceneColorSampler. They are drawn before the
		///        priority groups.
		[[nodiscard]] const QueuedRenderableCollection& GetSceneColorSamplers() const { return m_sceneColorSamplers; }

		/// @brief Sorts every priority group of transparent objects from far to near. Main thread only.
		/// @param camera The camera that views them.
		void SortByDepth(const Camera& camera);

		uint32 GetGroupId() const { return m_groupId; }

		PriorityMap::iterator begin() { return m_priorityGroups.begin(); }
		PriorityMap::iterator end() { return m_priorityGroups.end(); }

	private:
		uint32 m_groupId;
		RenderQueue& m_queue;
		PriorityMap m_priorityGroups;
		QueuedRenderableCollection m_sceneColorSamplers;
	};

	class RenderQueue
	{
	public:
		signal<bool(Renderable& renderable, uint8 groupID, uint16 priority, RenderQueue& queue)> renderableQueued;

	public:
        typedef std::map<uint8, std::unique_ptr<RenderQueueGroup>> RenderQueueGroupMap;

	protected:
		RenderQueueGroupMap m_groups;
		uint8 m_defaultGroup;
		uint16 m_defaultRenderablePriority;
		bool m_mergingFigureParts { false };
		bool m_queueingShadowCasters { false };
		bool m_joiningModelShadows { false };
		bool m_samplingSceneColor { false };
		const PortalInteriorView* m_interiorView { nullptr };
		bool m_occlusionCulling { false };

	public:
		RenderQueue();
		virtual ~RenderQueue();

		void Clear();

		/// @brief Whether anything queued for the forward pass (the Transparent group and above) samples the copy of
		///        the scene colour, such as water.
		[[nodiscard]] bool IsSamplingSceneColor() const { return m_samplingSceneColor; }

		/// @brief Tells figures to queue their opaque parts as one draw instead of one per part.
		/// @details Only for shadow maps, which know no materials. See SkinnedShadowCaster.
		void SetMergingFigureParts(const bool enable) { m_mergingFigureParts = enable; }

		/// @brief Whether figures queue their opaque parts as one draw.
		[[nodiscard]] bool IsMergingFigureParts() const { return m_mergingFigureParts; }

		/// @brief Tells world models to queue their joined shadow parts instead of every solid part.
		/// @details Only for shadow maps. See AddShadowSubMeshes.
		void SetJoiningModelShadows(const bool enable) { m_joiningModelShadows = enable; }

		/// @brief Whether world models queue their joined shadow parts.
		[[nodiscard]] bool IsJoiningModelShadows() const { return m_joiningModelShadows; }

		/// @brief Tells objects that they are queued for a shadow map instead of a view.
		void SetQueueingShadowCasters(const bool enable) { m_queueingShadowCasters = enable; }

		/// @brief Whether objects are queued for a shadow map.
		[[nodiscard]] bool IsQueueingShadowCasters() const { return m_queueingShadowCasters; }

		/// @brief Limits ProcessVisibleObject to what an eye in enclosed rooms can see.
		/// @param view The view out of the rooms, or nullptr for no limit. Must outlive its use here.
		void SetInteriorView(const PortalInteriorView* view) { m_interiorView = view; }

		/// @brief Gets the limit set by SetInteriorView, nullptr for none.
		[[nodiscard]] const PortalInteriorView* GetInteriorView() const { return m_interiorView; }

		/// @brief Lets ProcessVisibleObject leave out what is hidden behind something else. See OcclusionCuller.
		void SetOcclusionCulling(const bool enable) { m_occlusionCulling = enable; }

		void AddRenderable(Renderable& renderable, uint8 groupId, uint16 priority);

		void AddRenderable(Renderable& renderable, uint8 groupId);

		void AddRenderable(Renderable& renderable);

		/// @brief Sorts all renderables by material to reduce GPU state changes, except in the Transparent group.
		/// What is blended needs the right order instead, see RenderQueueGroup::SortByDepth.
		/// Only sorts collections that have more than minRenderablesForSorting items.
		/// Call this method after adding all renderables but before rendering.
		/// @param minRenderablesForSorting The minimum number of renderables before sorting is applied (default: 8)
		void SortByMaterial(size_t minRenderablesForSorting = 8);
		
		[[nodiscard]] RenderQueueGroup* GetQueueGroup(uint8 groupId);

		[[nodiscard]] uint8 GetDefaultQueueGroup() const { return m_defaultGroup; }

		void SetDefaultRenderablePriority(const uint16 priority) { m_defaultRenderablePriority = priority; }

		[[nodiscard]] uint16 GetDefaultRenderablePriority() const { return m_defaultRenderablePriority; }

		void SetDefaultQueueGroup(const uint8 group) { m_defaultGroup = group; }

		void Combine(const RenderQueue& other);

		/// @brief Queues an object if the camera sees it.
		/// @param movableObject The object.
		/// @param camera The camera.
		/// @param onlyShadowCasters Whether to leave out what casts no shadow.
		/// @param isInView Whether the object's bounds are known to be in the camera's frustum.
		void ProcessVisibleObject(MovableObject& movableObject, Camera& camera, bool onlyShadowCasters, bool isInView = false);


		RenderQueueGroupMap::iterator begin() { return m_groups.begin(); }
		RenderQueueGroupMap::iterator end() { return m_groups.end(); }
	};
}
