// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <chrono>

#include "instance_batcher.h"
#include "queued_renderable_visitor.h"
#include "render_queue.h"
#include "render_operation.h"
#include "base/render_clock.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "graphics/shader_types.h"
#include "graphics/vertex_index_data.h"
#include "atmosphere_settings.h"
#include "scene_graph/wind_state.h"

#include "camera.h"
#include "entity.h"
#include "light.h"
#include "manual_render_object.h"
#include "movable_object.h"
#include "occlusion_culling.h"
#include "particle_emitter.h"
#include "ribbon_trail.h"
#include "scene_node.h"
#include "shadow_caster.h"
#include "math/ray.h"
#include "world_model_portal_culling.h"

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "debug_geometry_interface.h"


namespace mmo
{
	class Scene;
	class Material;
	class WorldModelInstance;

	class SceneQueuedRenderableVisitor final : public QueuedRenderableVisitor
	{
	public:
		void Visit(RenderablePass& rp) override;
		bool Visit(const Pass& p) override;
		void Visit(Renderable& r, uint32 groupId) override;

	public:
		/// Target SM to send renderables to
		Scene* targetScene { nullptr };
		/// Scissoring if requested?
		bool scissoring { false };
	};

	/// @brief Which shadow casters a shadow map pass draws.
	enum class ShadowCasterKind : uint8
	{
		/// @brief Every shadow caster.
		All,

		/// @brief Casters without an alpha test: terrain, buildings, rocks, trunks.
		Solid,

		/// @brief Alpha-tested casters: leaves and other cut-out cards, which real light falls through.
		Canopy
	};

	/// Base class of a scene query.
	class SceneQuery
	{
	protected:
		Scene& m_scene;
		uint32 m_queryMask{ 0xffffffff };
		uint32 m_queryTypeMask{ 0xffffffff };

	public:
		explicit SceneQuery(Scene& scene);
		virtual ~SceneQuery() = default;

		/// @brief Filters which movable objects will be returned by the query.
		///	A movable object will only be returned if a bitwise AND operation between
		///	this mask and the movable objects query mask returns a non-zero value.
		///	By default, this mask is set to 0xffffffff, which means that all movable
		///	objects will be returned.
		virtual void SetQueryMask(const uint32 mask) { m_queryMask = mask; }

		/// @brief Gets the query mask used by the query.
		virtual uint32 GetQueryMask() const { return m_queryMask; }

		/// @brief Filters which types of movable objects will be returned by the query.
		virtual void SetQueryTypeMask(const uint32 mask) { m_queryTypeMask = mask; }

		/// @brief Gets the query type mask.
		virtual uint32 GetQueryTypeMask() const { return m_queryTypeMask; }
	};

	typedef std::vector<MovableObject*> SceneQueryResult;

	/// Listener interface for scene queries.
	class SceneQueryListener
	{
	public:
		virtual ~SceneQueryListener() = default;

	public:
		/// @brief Called whenever a movable object has been found by a scene query.
		/// @param object Reference to the movable object which has been hit by a query.
		/// @returns false to stop the query, true to continue.
		virtual bool QueryResult(MovableObject& object) = 0;
	};

	/// Abstract base class for region based scene queries.
	class RegionSceneQuery : public SceneQuery, public SceneQueryListener
	{
	private:
		SceneQueryResult m_lastResult;

	public:
		explicit RegionSceneQuery(Scene& scene);
		virtual ~RegionSceneQuery() = default;

	public:
		/// @brief Executes the scene query with itself as a listener.
		virtual const SceneQueryResult& Execute();

		/// @brief Executes the scene query with a specific listener.
		/// @param listener The listener to call on hit results.
		virtual void Execute(SceneQueryListener& listener) = 0;

		/// Gets the last result of the query if it has been executed without an external listener.
		const SceneQueryResult& GetLastResult() const { return m_lastResult; }

		/// Clears the last query results.
		void ClearResult() { m_lastResult.clear(); }

	public:
		/// @copydoc SceneQueryListener::QueryResult
		bool QueryResult(MovableObject& first) override;
	};

	/// @brief Specialized scene query to perform axis aligned bounding box based queries.
	class AABBSceneQuery : public RegionSceneQuery
	{
	protected:
		AABB m_aabb;

	public:
		explicit AABBSceneQuery(Scene& scene);
		virtual ~AABBSceneQuery() = default;

	public:
		/// @brief Sets the bounding box to use when executing the scene query.
		void SetBox(const AABB& box) { m_aabb = box; }

		/// @brief Gets the axis aligned bounding box used by the query. 
		const AABB& GetBox() const { return m_aabb; }

		/// @copydoc RegionSceneQuery::Execute
		virtual void Execute(SceneQueryListener& listener) override;
	};

	/// @brief Specialized scene query to perform sphere based queries.
	class SphereSceneQuery : public RegionSceneQuery
	{
	protected:
		Sphere m_sphere;

	public:
		explicit SphereSceneQuery(Scene& scene);
		virtual ~SphereSceneQuery() = default;

	public:
		/// @brief Sets the sphere to be used by the query.
		void SetSphere(const Sphere& sphere) { m_sphere = sphere; }

		/// @brief Gets the sphere used by the query.
		const Sphere& GetSphere() const { return m_sphere; }

		/// @copydoc RegionSceneQuery::Execute
		virtual void Execute(SceneQueryListener& listener) override;
	};

	/// @brief Special listener for ray scene queries which not only provides the object but also the distance to the origin of the ray.
	class RaySceneQueryListener
	{
	public:
		virtual ~RaySceneQueryListener() = default;

	public:
		virtual void NotifyObjectChecked(MovableObject& obj) = 0;

		/// @brief Callback for when a movable object was hit by the raycast.
		/// @param obj The object that was hit.
		/// @param distance The distance to the origin of the ray.
		virtual bool QueryResult(MovableObject& obj, float distance) = 0;
	};

	/// @brief Result of a ray scene query.
	struct RaySceneQueryResultEntry
	{
		/// Distance along the ray
		float distance;

		/// The movable
		MovableObject* movable;

		/// Comparison operator for sorting
		bool operator < (const RaySceneQueryResultEntry& rhs) const
		{
			return this->distance < rhs.distance;
		}
	};

	typedef std::vector<RaySceneQueryResultEntry> RaySceneQueryResult;

	/// @brief Specialized scene query to perform ray-cast based queries.
	class RaySceneQuery : public SceneQuery, public RaySceneQueryListener
	{
	protected:
		Ray m_ray;

	private:
		bool m_sortByDistance = false;
		uint16_t m_maxResults = 0;
		RaySceneQueryResult m_result;
		bool m_debugHitTests = false;
		std::vector<MovableObject*> m_debugHitTestResults;

	public:
		explicit RaySceneQuery(Scene& scene);
		virtual ~RaySceneQuery() = default;

	public:
		void NotifyObjectChecked(MovableObject& obj) override;

		/// @brief Sets the ray to be used by the query.
		virtual void SetRay(const Ray& ray) { m_ray = ray; }

		/// @brief Gets the ray to be used by the query.
		virtual const Ray& GetRay() const { return m_ray; }

		/// @brief Sets whether to sort the results based on their distance.
		/// @param sort true to sort objects by their distance (closest ones come first).
		/// @param maxResults Maximum number of results to be returned. If set to 0, all results will be returned.
		virtual void SetSortByDistance(bool sort, uint16_t maxResults = 0) { m_sortByDistance = sort; m_maxResults = maxResults; }

		/// @breif Gets whether to sort results by their distance.
		virtual bool GetSortByDistance() const { return m_sortByDistance; }

		/// @brief Gets the maximum amount of results to be returned. 0 if all results should be returned.
		virtual uint16_t GetMaxResults() const { return m_maxResults; }

		/// @brief Executes the query with itself as hit result listener.
		virtual const RaySceneQueryResult& Execute();

		/// @brief Executes the query with a specific listener.
		/// @param listener The listener to use for reporting hit results.
		virtual void Execute(RaySceneQueryListener& listener);

		/// @brief Gets the result of the last query execution without an external listener.
		const RaySceneQueryResult& GetLastResult() const { return m_result; }

		/// @brief Clears the result from the last execution without an external listener.
		void ClearResult() { m_result.clear(); }

		bool IsDebuggingHitTestResults() const { return m_debugHitTests; }

		void SetDebugHitTestResults(bool debug) { m_debugHitTests = debug; }

		/// Gets the debug hit test results, which are objects that were tested for intersection with the ray cast.
		const std::vector<MovableObject*>& GetDebugHitTestResults() const { return m_debugHitTestResults; }

	public:
		/// @copydoc RaySceneQueryListener::QueryResult
		bool QueryResult(MovableObject& obj, float distance) override;
	};

	/// This class contains all objects of a scene that can be rendered.
	class Scene
		: public NonCopyable
	{
	public:
		typedef std::map<String, std::unique_ptr<Camera>> Cameras;
        typedef std::map<String, std::unique_ptr<SceneNode>> SceneNodes;

	public:
		Scene();

		virtual ~Scene() override = default;

		/// Removes everything from the scene, completely wiping it.
		virtual void Clear();

	public:
		// Camera management
		
		/// Creates a new camera using the specified name.
		/// @param name Name of the camera. Has to be unique to the scene.
		/// @returns nullptr in case of an error (like a camera with the given name already exists).
		Camera* CreateCamera(const String& name);

		/// Destroys a given camera.
		/// @param camera The camera to remove.
		void DestroyCamera(const Camera& camera);

		/// Destroys a camera using a specific name.
		/// @param name Name of the camera to remove.
		void DestroyCamera(const String& name);

		void DestroyEntity(const Entity& entity);

		void DestroySceneNode(const SceneNode& sceneNode);

		Light& CreateLight(const String& name, LightType type);

		void DestroyLight(const Light& light);

		bool HasEntity(const String& name) const;

		Entity* GetEntity(const String& name) const;

		/// Tries to find a camera by name.
		/// @param name Name of the searched camera.
		/// @returns Pointer to the camera or nullptr if the camera does not exist.
		[[nodiscard]] Camera* GetCamera(const String& name);

		[[nodiscard]] Camera* GetCamera(uint32 index) const;

		[[nodiscard]] uint32 GetCameraCount() const { return m_cameras.size(); }
		
		bool HasCamera(const String& name);

		/// Destroys all registered cameras.
		void DestroyAllCameras();

		SceneNode& GetRootSceneNode();

		SceneNode& CreateSceneNode();

		SceneNode& CreateSceneNode(const String& name);

		Entity* CreateEntity(const String& entityName, const String& meshName);

		Entity* CreateEntity(const String& entityName, const MeshPtr& mesh);
		
		RenderQueue& GetRenderQueue();

		std::vector<Entity*> GetAllEntities() const;

		/// @brief Registers a WorldModelInstance for pre-render portal culling updates.
		/// @param instance The instance to register.
		void RegisterWorldModelInstance(WorldModelInstance* instance);

		/// @brief Unregisters a WorldModelInstance from pre-render portal culling updates.
		/// @param instance The instance to unregister.
		void UnregisterWorldModelInstance(WorldModelInstance* instance);

		virtual std::unique_ptr<AABBSceneQuery> CreateAABBQuery(const AABB& box);

		virtual std::unique_ptr<SphereSceneQuery> CreateSphereQuery(const Sphere& sphere);

		virtual std::unique_ptr<RaySceneQuery> CreateRayQuery(const Ray& ray);

		void SetFogEnabled(bool enable) { m_fogEnabled = enable; }

		bool IsFogEnabled() const { return m_fogEnabled; }

		/// @brief Gets the seconds elapsed since the scene was created.
		/// @remark This is the same value the forward camera constant buffer publishes as `time`
		///			and the material graph's Time node reads, so screen-space passes animating
		///			alongside materials stay in step with them.
		[[nodiscard]] float GetElapsedTime() const { return m_elapsedTime; }

		/// @brief Sets the tunable base values of the height fog (cvars, editor sliders).
		void SetAtmosphereParameters(const AtmosphereParameters& parameters) { m_atmosphereParameters = parameters; }

		/// @brief Gets the tunable base values of the height fog.
		[[nodiscard]] const AtmosphereParameters& GetAtmosphereParameters() const { return m_atmosphereParameters; }

		/// @brief Sets the time-of-day fog values. Written by SkyComponent every update.
		void SetAtmosphereTimeOfDay(const AtmosphereTimeOfDay& timeOfDay) { m_atmosphereTimeOfDay = timeOfDay; }

		/// @brief Gets the time-of-day fog values.
		[[nodiscard]] const AtmosphereTimeOfDay& GetAtmosphereTimeOfDay() const { return m_atmosphereTimeOfDay; }

		/// @brief Sets the wind of this frame. Written by the host's WindSimulation every update.
		void SetWind(const WindState& wind) { m_wind = wind; }

		/// @brief Gets the wind of this frame (read by the volumetric fog pass).
		[[nodiscard]] const WindState& GetWind() const { return m_wind; }

		/// @brief Computes the combined fog density CombineAtmosphere would produce from the current
		///        atmosphere parameters and time-of-day values. Density does not depend on the
		///        reference height, so this needs none.
		/// @return The combined density (base density × time-of-day multiplier), or 0 when fog is
		///         disabled.
		[[nodiscard]] float GetCombinedFogDensity() const;

		/// @brief Whether the combined atmosphere has a visible distance fog (fog enabled, end beyond
		///        start and a non-zero opacity).
		[[nodiscard]] bool HasActiveDistanceFog() const;

		const ConstantBufferPtr& GetCameraBuffer() const { return m_psCameraBuffer; }

		void RefreshCameraBuffer(const Camera& camera);

		IDebugGeometry& GetDebugGeometry();

	protected:
		virtual std::unique_ptr<SceneNode> CreateSceneNodeImpl();

		virtual std::unique_ptr<SceneNode> CreateSceneNodeImpl(const String& name);

	public:
		/// Renders the current scene by using a specific camera as the origin.
		void Render(Camera& camera, PixelShaderType shaderType);

		/// @brief Fills the render queue with what a camera sees: updates the portal culling of the world models,
		///        walks the scene and adds the effects. Render does this itself, before it draws.
		/// @param camera The camera. Must have been created by this scene.
		/// @param onlyShadowCasters Whether the camera belongs to a shadow map: only casters, no effects, and no
		///        limit from inside enclosed rooms.
		void QueueVisibleObjects(Camera& camera, bool onlyShadowCasters);

		/// @brief Advances per-frame simulation work that is independent of any render pass:
		///        particle emitters and ribbon trails. Particle integration runs in parallel on
		///        the TaskSystem (serial when uninitialized, e.g. in the editor); GPU buffer
		///        rebuilds happen on the calling (main) thread after the join.
		///
		/// Call once per frame from the game update (WorldState::OnIdle does this). Scenes whose
		/// owner never calls it keep working: Render() falls back to running it inline during the
		/// primary queue-build pass, exactly like the old in-render simulation did.
		void UpdateSimulation();

		/// @brief Controls whether a Forward-type Scene::Render call should skip opaque
		/// render queue groups (< Transparent). Used by the deferred renderer to avoid
		/// re-rendering opaque geometry in the transparent pass.
		void SetForwardTransparentOnly(bool value) { m_forwardTransparentOnly = value; }

		/// @brief Further restricts a forward-transparent-only pass to render queue groups in
		///        [firstGroup, endGroup). Lets the deferred renderer split its forward pass, e.g. to
		///        draw editor overlays after bloom. Reset to the full range when done.
		/// @param firstGroup First group id that is rendered.
		/// @param endGroup Group id one past the last rendered group.
		void SetForwardGroupRange(const uint32 firstGroup, const uint32 endGroup) { m_forwardGroupFirst = firstGroup; m_forwardGroupEnd = endGroup; }

		/// @brief Makes forward materials write linear HDR instead of tone-mapped display colour.
		/// @remark Only DeferredRenderer sets this, around its own forward pass, because its
		///         TonemapPass tone maps the whole frame afterwards. Every standalone forward render
		///         (editor previews, the client's model frames, the minimap baker) leaves it false.
		void SetForwardOutputLinear(const bool linear) { m_forwardOutputLinear = linear; }

		/// @brief Whether forward materials currently write linear HDR.
		[[nodiscard]] bool IsForwardOutputLinear() const { return m_forwardOutputLinear; }

		/// @brief Tells forward materials which exposure the tone mapping pass will apply.
		/// @remark Only meaningful together with SetForwardOutputLinear: unlit materials and scene-colour
		///         samples convert between display-referred and linear HDR, and that conversion is only
		///         the inverse of the TonemapPass when it uses the same exposure.
		void SetForwardExposure(const float exposure) { m_forwardExposure = exposure; }

		/// @brief The exposure forward materials assume. See SetForwardExposure.
		[[nodiscard]] float GetForwardExposure() const { return m_forwardExposure; }

		/// @brief When set, Render() reuses the render queue built by a previous pass this frame
		/// instead of rebuilding it (running FindVisibleObjects / occlusion culling again). Used by
		/// the deferred renderer's depth pre-pass: the pre-pass builds the queue once and the
		/// G-Buffer pass that follows reuses it. Rebuilding twice per frame would double-run the
		/// terrain occlusion-culling state machine and cause horizon flicker.
		void SetReuseRenderQueue(bool value) { m_reuseRenderQueue = value; }

		/// @brief Whether this pass redraws the queue a preceding pass of the same view built (the
		///        G-Buffer pass after the depth pre-pass).
		/// @remark Renderables that change per-frame state while drawing (terrain LOD, occlusion
		///         queries) must leave it alone in such a pass, so both passes draw identical geometry.
		[[nodiscard]] bool IsReusingRenderQueue() const { return m_reuseRenderQueue; }

		/// @brief When set, a ShadowMap-typed Render() (used for the deferred depth pre-pass of the
		/// main view) builds the full visible set rather than only shadow casters, so the queue can
		/// be reused by the following G-Buffer pass without dropping non-shadow-casting objects.
		void SetDepthPrepass(bool value) { m_depthPrepass = value; }

		void UpdateSceneGraph();

		/// @brief Called by Entity::PopulateRenderQueue to defer skeletal bone-matrix evaluation.
		///        All entities queued during a pass are computed in parallel (TaskSystem) right
		///        before that pass renders, then their bone matrices upload on the main thread.
		void QueueAnimationUpdate(Entity& entity);

	private:
		/// @brief Shared body of UpdateSimulation(); Render()'s inline fallback passes false so
		///        the scene keeps falling back until the owner actually drives simulation itself.
		void UpdateSimulationImpl(bool externallyDriven);

		/// @brief Adds the effects and ribbons in view to the render queue.
		void QueueEffects(const Camera& camera);

		/// @brief Fork-join processing of the entities queued via QueueAnimationUpdate:
		///        prime caches (main) → compute bone matrices (workers) → upload (main).
		void ProcessPendingAnimationUpdates();

	public:
		/// @brief Switches leaving out what is hidden behind something else, for all scenes. Off by default. See
		///        OcclusionCuller.
		static void SetOcclusionCullingEnabled(const bool enabled) { s_occlusionCulling = enabled; }

		/// @brief Gets what decides which parts of the scene are hidden behind others.
		[[nodiscard]] OcclusionCuller& GetOcclusionCuller() { return m_occlusionCuller; }

		/// @brief Leaves out what was hidden in the last frames when the scene is rendered with this camera, until
		///        EndOcclusionCulling. Only for the one camera that the player looks through.
		void BeginOcclusionCulling(const Camera& camera);

		/// @brief Tests what is hidden behind the depth buffer that is bound, for the next frames. Call it after all
		///        solid objects are drawn.
		void EndOcclusionCulling(const Camera& camera);

		/// @brief Draws a renderable with the shader type of the current pass.
		/// @param renderable The renderable.
		/// @param groupId The render queue group it belongs to.
		/// @param joinedIndexCount If not 0, the number of indices to draw from the renderable's first one on, which
		///        covers the renderables behind it as well (see InstancedDrawRun::joinedIndexCount).
		void RenderSingleObject(Renderable& renderable, uint32 groupId, size_t joinedIndexCount = 0);

		/// @brief Enables or disables merging equal static meshes of a pass into instanced draws.
		/// @remark On by default, see InstanceBatcher. The switch exists for A/B measurements.
		static void SetDrawMergingEnabled(const bool enabled) { s_drawMerging = enabled; }

		/// @brief Returns whether equal static meshes of a pass are merged into instanced draws.
		[[nodiscard]] static bool IsDrawMergingEnabled() { return s_drawMerging; }

		/// @brief Enables or disables drawing the opaque parts of a figure into shadow maps in one call.
		/// @remark On by default, see SkinnedShadowCaster. The switch exists for A/B measurements.
		static void SetFigureShadowMergingEnabled(const bool enabled) { s_figureShadowMerging = enabled; }

		/// @brief Returns whether the opaque parts of a figure are drawn into shadow maps in one call.
		[[nodiscard]] static bool IsFigureShadowMergingEnabled() { return s_figureShadowMerging; }

		/// @brief Enables or disables drawing the solid parts of a world model into shadow maps in one call.
		/// @remark On by default, see AddShadowSubMeshes. The switch exists for A/B measurements.
		static void SetModelShadowMergingEnabled(const bool enabled) { s_modelShadowMerging = enabled; }

		/// @brief Sets up to which distance the merged parts of world models are drawn into the depth pre-pass.
		/// @details The pre-pass draws everything twice to save the pixels hidden behind something. What is far away
		///          or small hides few pixels, but a town has thousands of such parts and millions of triangles in
		///          them. They are still tested against the depth of what is near.
		/// @param distance The distance in world units, beyond which (and for clutter at any distance) the parts are
		///        left out. 0 = the pre-pass draws everything.
		static void SetDepthPrepassDistance(const float distance) { s_depthPrepassDistance = distance; }

		/// @brief Gets the distance set by SetDepthPrepassDistance.
		[[nodiscard]] static float GetDepthPrepassDistance() { return s_depthPrepassDistance; }

		/// @brief Lets worker threads help to find what the camera and the shadow maps see.
		/// @remark On by default, see OctreeSearch. The switch exists for A/B measurements.
		static void SetParallelCullingEnabled(const bool enabled) { s_parallelCulling = enabled; }

		/// @brief Returns whether worker threads help to find what the camera and the shadow maps see.
		[[nodiscard]] static bool IsParallelCullingEnabled() { return s_parallelCulling; }

		/// @brief Finds the objects that cast a shadow into at least one of several shadow maps, in a single traversal.
		///        The cascaded shadow renderer calls this once per frame for all maps it is about to draw.
		/// @param views The shadow maps. Their cameras must not change until the maps are drawn.
		/// @param outCasters Receives the casters (cleared first).
		/// @remark Rendering distances (SetRenderingDistance) do not apply to shadow casters.
		virtual void GatherShadowCasters(const std::vector<ShadowView>& views, std::vector<ShadowCaster>& outCasters);

		/// @brief Renders the casters found for a shadow map into the currently bound map. Reuses the scene
		///        render queue and the normal RenderVisibleObjects path, so animated casters update
		///        through the same (frame-cached) animation code as the main view pass.
		/// @param cascadeCamera The orthographic shadow camera of this map.
		/// @param casters Casters found by GatherShadowCasters. Those this map does not see are skipped.
		/// @param view The index of this map among those given to GatherShadowCasters.
		/// @param kind Which casters to draw. The others stay queued for RenderQueuedShadowCasters.
		void RenderShadowCasters(Camera& cascadeCamera, const std::vector<ShadowCaster>& casters, size_t view, ShadowCasterKind kind = ShadowCasterKind::All);

		/// @brief Draws another kind of the casters queued by the RenderShadowCasters call right before this one, into
		///        the currently bound shadow map. Saves culling and queueing them a second time.
		/// @param cascadeCamera The camera of that call, unchanged since.
		/// @param kind Which casters to draw.
		void RenderQueuedShadowCasters(Camera& cascadeCamera, ShadowCasterKind kind);

		ManualRenderObject* CreateManualRenderObject(const String& name);

		void DestroyManualRenderObject(const ManualRenderObject& object);

		[[nodiscard]] float GetShadowFarDistance() const { return m_defaultShadowFarDist; }

		[[nodiscard]] float GetShadowFarDistanceSquared() const { return m_defaultShadowFarDist * m_defaultShadowFarDist; }

		void SetShadowFarDistance(const float value) { m_defaultShadowFarDist = value; m_defaultShadowFarDistSquared = value * value; }

		void SetShadowDirLightTextureOffset(float offset) { m_shadowTextureOffset = offset; }

		void SetShadowDirectionalLightExtrusionDistance(float dist)
		{
			m_shadowDirLightExtrudeDist = dist;
		}

		float GetShadowDirectionalLightExtrusionDistance() const
		{
			return m_shadowDirLightExtrudeDist;
		}

		/** Gets the proportional distance which a texture shadow which is generated from a
		directional light will be offset into the camera view to make best use of texture space.
		*/
		float GetShadowDirLightTextureOffset() const { return m_shadowTextureOffset; }

		/// @brief Freezes or unfreezes the rendering to debug culling. If frozen, the render queue will not be updated any
		///        more, which will allow to view the scene of the frozen camera perspective with a new camera transformation
		///        to debug which objects were rendered during the frozen frame.
		///        If rendering was already frozen when trying to refreeze, nothing will happen (as the previous frozen frame will
		///		   still be used for rendering).
		/// @param freeze true to freeze rendering, false to unfreeze.
		void FreezeRendering(const bool freeze) { m_frozen = freeze; }

		/// @brief Determines whether rendering is currently frozen.
		bool IsRenderingFrozen() const { return m_frozen; }

		/// @brief Gets the currently active camera being used for rendering.
		/// @return Pointer to the active camera, or nullptr if not currently rendering.
		Camera* GetActiveCamera() const { return m_activeCamera; }

		/// @brief Whether the current render pass draws shadow casters into a shadow map with a
		///        shadow camera (a ShadowMap-typed pass that is not the main-view depth pre-pass).
		/// @remark Renderables whose per-frame state is tied to the main view (terrain LOD, GPU
		///         occlusion queries) must not update it during such a pass.
		[[nodiscard]] bool IsShadowCasterPass() const { return m_pixelShaderType == PixelShaderType::ShadowMap && !m_depthPrepass; }

		MaterialPtr GetDefaultMaterial();

		/// @brief Gets all lights in the scene.
		/// @return A vector of all lights in the scene.
		std::vector<Light*> GetAllLights() const;

		// Particle emitter management

		/// Creates a new particle emitter using the specified name.
		/// @param name Name of the emitter. Has to be unique to the scene.
		/// @returns Pointer to the created emitter.
		ParticleEmitter* CreateParticleEmitter(const String& name);

		/// Destroys a given particle emitter.
		/// @param emitter The emitter to remove.
		void DestroyParticleEmitter(const ParticleEmitter& emitter);

		/// Destroys a particle emitter using a specific name.
		/// @param name Name of the emitter to remove.
		void DestroyParticleEmitter(const String& name);

		/// @brief Sets the graphics options for effects. They apply to everything that is spawned from now on.
		void SetParticleQuality(const ParticleQuality& quality) { m_particleQuality = quality; }

		[[nodiscard]] const ParticleQuality& GetParticleQuality() const { return m_particleQuality; }

		/// @brief Advances the effects of the scene by a given time and builds the vertices of those in view.
		/// @details UpdateSimulation does this with the time since the last frame. Effects out of view, or too small to be
		///          seen, are only simulated now and then.
		/// @param deltaTime Time in seconds.
		void UpdateParticles(float deltaTime);

		/// @brief Gets all particle emitters in the scene.
		/// @return A vector of all particle emitters in the scene.
		std::vector<ParticleEmitter*> GetAllParticleEmitters() const;

		// Ribbon trail management

		/// Creates a new ribbon trail using the specified name.
		/// @param name Name of the trail. Has to be unique to the scene.
		/// @returns Pointer to the created trail.
		RibbonTrail* CreateRibbonTrail(const String& name);

		/// Destroys a given ribbon trail.
		/// @param trail The trail to remove.
		void DestroyRibbonTrail(const RibbonTrail& trail);

		/// Destroys a ribbon trail using a specific name.
		/// @param name Name of the trail to remove.
		void DestroyRibbonTrail(const String& name);

		/// @brief Gets all ribbon trails in the scene.
		/// @return A vector of all ribbon trails in the scene.
		std::vector<RibbonTrail*> GetAllRibbonTrails() const;

		const Vector3& GetAmbientColor() const { return m_ambientColor; }

		void SetAmbientColor(const Vector3& color)
		{
			m_ambientColor = color;
		}

		/// @brief Sets the primary directional light used for forward-rendered lighting.
		/// Should be the scene's sun/moon light. Called by SkyComponent and DeferredRenderer.
		void SetPrimaryDirectionalLight(Light* light) { m_primaryDirectionalLight = light; }

		/// @brief Gets the primary directional light used for forward-rendered lighting.
		[[nodiscard]] Light* GetPrimaryDirectionalLight() const { return m_primaryDirectionalLight; }

		// ============================================================================
		// Visible Light System - For efficient light gathering with frustum culling
		// ============================================================================

		/// @brief Information about a visible light for rendering.
		/// Contains pre-computed data for efficient shader upload.
		struct VisibleLightInfo
		{
			Light* light = nullptr;
			Vector3 position;
			Vector3 direction;
			Vector3 color;
			float range = 0.0f;
			float intensity = 1.0f;
			float innerConeAngle = 0.0f;   // Full inner cone angle in degrees (spot lights)
			float outerConeAngle = 0.0f;   // Full outer cone angle in degrees (spot lights)
			float fogScattering = 1.0f;    // Multiplier on scattering into volumetric fog
			LightType type = LightType::Point;
			bool castsShadows = false;
			float priority = 0.0f;  // Higher priority = more important light
		};

		/// @brief Statistics about light rendering for the current frame.
		struct LightRenderStats
		{
			uint32 totalLightsInScene = 0;       // Total number of lights in the scene
			uint32 visibleLights = 0;            // Lights that passed frustum culling
			uint32 directionalLights = 0;        // Number of directional lights
			uint32 pointLights = 0;              // Number of point lights  
			uint32 spotLights = 0;               // Number of spot lights
			uint32 lightsRendered = 0;           // Actual lights sent to shader (may be capped)
			uint32 shadowCastingLights = 0;      // Lights that cast shadows
		};

		/// @brief Gets the clock flickering lights run on, in seconds, wrapped once an hour.
		[[nodiscard]] static float GetFlickerTime();

		/// @brief Gathers all visible lights for rendering with frustum culling and priority sorting.
		/// @param camera The camera to use for frustum culling.
		/// @param maxLights Maximum number of lights to return (0 = no limit).
		/// @param out Reused output buffer, cleared and filled with the visible lights. Passing a
		///            persistent buffer avoids a per-frame heap allocation on the render hot path.
		virtual void GatherVisibleLights(const Camera& camera, uint32 maxLights, std::vector<VisibleLightInfo>& out);

		/// @brief Convenience overload that allocates and returns the visible light list.
		std::vector<VisibleLightInfo> GatherVisibleLights(const Camera& camera, uint32 maxLights = 0)
		{
			std::vector<VisibleLightInfo> out;
			GatherVisibleLights(camera, maxLights, out);
			return out;
		}

		/// @brief Gets what a camera sees of the world from inside enclosed rooms (WorldModelGroupFlags::Enclosed).
		/// @param camera The camera. The answer is the one of its last Render pass that built the queue.
		/// @return The view out of the rooms, or nullptr when the camera is not in enclosed rooms.
		[[nodiscard]] const PortalInteriorView* GetEnclosedView(const Camera& camera) const
		{
			return m_interiorViewCamera == &camera && m_interiorView.enclosed ? &m_interiorView : nullptr;
		}

		/// @brief Gets the light render statistics from the last GatherVisibleLights call.
		/// @return Reference to the light render statistics.
		const LightRenderStats& GetLightRenderStats() const { return m_lightRenderStats; }

	protected:
		/// @brief Calculates the priority of a light for rendering.
		/// Higher priority means the light should be rendered first.
		/// @param light The light to calculate priority for.
		/// @param cameraPosition The position of the camera.
		/// @return Priority value (higher = more important).
		virtual float CalculateLightPriority(const Light& light, const Vector3& cameraPosition) const;

		/// @brief Light render statistics from the last gather operation.
		LightRenderStats m_lightRenderStats;

	protected:
		void RenderVisibleObjects();
		
		void InitRenderQueue();

		void PrepareRenderQueue();

		virtual void FindVisibleObjects(Camera& camera, bool onlyShadowCasters);

		void RenderObjects(const QueuedRenderableCollection& objects);

		/// @brief Whether the current pass leaves a queued renderable out: it is of another shadow caster kind than
		///        the pass draws, or stays out of the depth pre-pass.
		[[nodiscard]] bool IsLeftOutOfPass(const Renderable& renderable) const;

		/// @brief Copies the instances of the merged draws in m_instanceBatcher into m_mergedInstanceBuffer.
		/// @return false if there is no buffer to draw them from.
		bool UploadMergedInstances();

		/// @brief Draws several renderables of the same geometry and material with one instanced draw.
		/// @param first The first of the merged renderables, which provides geometry and material.
		/// @param run The run to draw.
		/// @param groupId The render queue group being drawn.
		void RenderMergedObjects(Renderable& first, const InstancedDrawRun& run, uint32 groupId);

		void RenderQueueGroupObjects(RenderQueueGroup& group);

		void NotifyLightsDirty();
		void FindLightsAffectingCamera(const Camera& camera);

		struct LightInfo
		{
			Light* light;
			LightType type;
			float range;
			Vector3 position;
			uint32 lightMask;
			bool castsShadow;

			bool operator==(const LightInfo& rhs) const
			{
				return light == rhs.light && type == rhs.type &&
					range == rhs.range && position == rhs.position && lightMask == rhs.lightMask && castsShadow == rhs.castsShadow;
			}

			bool operator!=(const LightInfo& rhs) const
			{
				return !(*this == rhs);
			}
		};

		typedef std::set<Light*> LightSet;
		typedef std::vector<LightInfo> LightInfoList;

		LightSet m_lightsAffectingCamera;
		LightInfoList m_cachedLightInfos;
		LightInfoList m_testLightInfos;
		uint32 m_lightsDirtyCounter { 0 };

		/// @brief Typedef for the light object map.
		typedef std::map<String, std::unique_ptr<Light>> LightObjectMap;

		/// @brief Gets the internal light map for derived class access.
		/// @return Reference to the light object map.
		const LightObjectMap& GetLightMap() const { return m_lights; }

	private:
		bool m_fogEnabled = false;
		Cameras m_cameras;
        SceneNodes m_sceneNodes;
		SceneNode* m_rootNode { nullptr };
		std::unique_ptr<RenderQueue> m_renderQueue;

		/// Reused across draw calls by RenderSingleObject so its constant-buffer vectors keep their
		/// capacity instead of reallocating every draw. Single-threaded submission only.
		RenderOperation m_renderOp{ 0u };

		/// The indices of a draw that covers several renderables. Only filled while RenderObjects runs.
		IndexData m_joinedIndices;

		/// Finds the merged draws of the collection being rendered.
		InstanceBatcher m_instanceBatcher;

		/// Receives the instances of the collection being rendered. Discarded on every upload.
		VertexBufferPtr m_mergedInstanceBuffer;

		OcclusionCuller m_occlusionCuller;

		/// The camera between BeginOcclusionCulling and EndOcclusionCulling.
		const Camera* m_occlusionCamera { nullptr };

		/// Global switch, see SetOcclusionCullingEnabled.
		static bool s_occlusionCulling;

		/// Global switch, see SetDrawMergingEnabled.
		static bool s_drawMerging;

		/// @brief Which casters the current shadow map pass draws.
		ShadowCasterKind m_shadowCasterKind { ShadowCasterKind::All };
		static bool s_figureShadowMerging;
		static bool s_modelShadowMerging;

		/// Global switch, see SetParallelCullingEnabled.
		static bool s_parallelCulling;
		static float s_depthPrepassDistance;


		typedef std::map<String, std::unique_ptr<Entity>> EntityMap;
		EntityMap m_entities;
		
		typedef std::map<String, std::unique_ptr<ManualRenderObject>> ManualRenderObjectMap;
		ManualRenderObjectMap m_manualRenderObjects;

		LightObjectMap m_lights;

		typedef std::map<String, std::unique_ptr<ParticleEmitter>> ParticleEmitterMap;
		ParticleEmitterMap m_particleEmitters;

		/// @brief Time in seconds between two steps of an effect that is not in view.
		static constexpr float UnseenParticleInterval = 0.1f;

		ParticleQuality m_particleQuality;
		std::unique_ptr<ParticleGeometry> m_particleGeometry;
		std::vector<ParticleSystem*> m_simulatedParticles;	///< Scratch list of UpdateParticles
		std::vector<ParticleSystem*> m_seenParticles;		///< Scratch list of UpdateParticles

		/// Skinned entities whose bone matrices are stale, queued during the current render
		/// pass's queue build and processed as one parallel batch before the pass renders.
		std::vector<Entity*> m_pendingAnimationUpdates;

		/// Wall-clock timestamp of the previous particle-system update, used to compute a single
		/// shared deltaTime for all emitters per frame (avoids per-emitter timing drift).
		RenderClock::TimePoint m_lastParticleUpdate;
		bool m_particleTimerInitialized { false };

		typedef std::map<String, std::unique_ptr<RibbonTrail>> RibbonTrailMap;
		RibbonTrailMap m_ribbonTrails;

		/// Registered WorldModelInstances for pre-render portal culling updates.
		std::vector<WorldModelInstance*> m_worldModelInstances;

		/// @brief What a camera inside a world model room sees of the outside; reused every pass.
		PortalInteriorView m_interiorView;

		/// @brief The camera m_interiorView belongs to, nullptr when it was in no room. Only compared, never used.
		const Camera* m_interiorViewCamera { nullptr };
		
		SceneQueuedRenderableVisitor m_renderableVisitor;

		float m_defaultShadowFarDist { 128.0f };
		float m_defaultShadowFarDistSquared{ 0.0f };
		float m_shadowTextureOffset{0.6f};
		float m_shadowTextureFadeStart{ 0.7f };
		float m_shadowTextureFadeEnd{ 0.9f };
		bool m_shadowTextureSelfShadow{ false };
		float m_shadowDirLightExtrudeDist{ 35.0f };

		MaterialPtr m_defaultMaterial;

		bool m_frozen{ false };

		Camera* m_activeCamera = nullptr;

		ConstantBufferPtr m_psCameraBuffer;

		AtmosphereParameters m_atmosphereParameters;

		AtmosphereTimeOfDay m_atmosphereTimeOfDay;

		/// @brief Wind of the current frame; see SetWind.
		WindState m_wind;

		PixelShaderType m_pixelShaderType = PixelShaderType::Forward;

		/// When true, Scene::RenderVisibleObjects skips groups below Transparent during
		/// a Forward pass. Set by the deferred renderer before its transparent pass so
		/// that opaque groups (already in the GBuffer) are not re-rendered.
		/// Never set this in non-deferred contexts (editor, model viewer).
		bool m_forwardTransparentOnly = false;

		/// @brief See SetForwardGroupRange. Only applies while m_forwardTransparentOnly is set.
		uint32 m_forwardGroupFirst = 0;
		uint32 m_forwardGroupEnd = std::numeric_limits<uint32>::max();

		/// @brief See SetForwardOutputLinear.
		bool m_forwardOutputLinear = false;

		/// @brief See SetForwardExposure.
		float m_forwardExposure = 1.0f;
		bool m_reuseRenderQueue = false;
		bool m_depthPrepass = false;

		/// Set once the owner drives UpdateSimulation() externally (per frame from the game
		/// update); Render() then no longer runs the simulation fallback inline.
		bool m_simulationExternallyDriven = false;

		Vector3 m_ambientColor = Vector3(0.04f, 0.035f, 0.03f);

		/// @brief Primary directional light for forward-rendered objects (e.g. translucent surfaces).
		/// Set by SkyComponent or DeferredRenderer each frame.
		Light* m_primaryDirectionalLight = nullptr;

		std::unique_ptr<IDebugGeometry> m_debugGeometry;

		/// @brief Time point when the scene was created, used to calculate elapsed time.
		std::chrono::steady_clock::time_point m_startTime { std::chrono::steady_clock::now() };

		/// @brief Elapsed time in seconds since the scene was created, updated each frame.
		float m_elapsedTime { 0.0f };
	};
}
