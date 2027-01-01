// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "world_model.h"
#include "world_model_areas.h"
#include "instanced_mesh_collision.h"
#include "mesh.h"
#include "movable_object.h"
#include "prop_kit.h"
#include "world_model_batch.h"
#include "world_model_batch_builder.h"
#include "world_model_portal_culling.h"
#include "math/plane.h"

#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace mmo
{
    class Scene;
    class SceneNode;
    class Entity;
    class Camera;
    class RenderQueue;
    class SubMesh;
    class Mesh;
    class Light;
    class ParticleSystem;

    /// @brief Represents a runtime instance of a world model placed in the scene.
    /// Handles rendering with portal culling, visibility determination, and collision.
    class WorldModelInstance : public MovableObject
    {
    public:
        /// @brief Creates a world model instance.
        /// @param name Unique name for this instance.
        /// @param worldModel The world model data to use.
        explicit WorldModelInstance(const String& name, WorldModelPtr worldModel);
        
        ~WorldModelInstance() override;

    public:
        /// @brief Gets the world model data.
        /// @return The world model.
        const WorldModelPtr& GetWorldModel() const { return m_worldModel; }

        /// @brief Sets the active doodad set.
        /// @param setIndex Index of the doodad set to activate.
        void SetActiveDoodadSet(uint32 setIndex);
        
        /// @brief Gets the active doodad set index.
        /// @return The active doodad set index.
        uint32 GetActiveDoodadSet() const { return m_activeDoodadSet; }

        /// @brief Determines which group the camera is currently inside.
        /// @param camera The camera to check.
        /// @return Index of the group the camera is in, or -1 if not in any group.
        int32 DetermineCurrentGroup(const Camera& camera) const;

        /// @brief Checks if a point is inside this world model.
        /// @param point The point to check in world space.
        /// @return True if the point is inside, false otherwise.
        bool IsPointInside(const Vector3& point) const;

        /// @brief Sets the zone of this placement: the one of all areas which name no zone themselves,
        ///        also in child world models. 0 = none.
        void SetPlacementZone(uint32 zoneId);

        /// @brief Gets the zone of this placement. @see SetPlacementZone
        [[nodiscard]] uint32 GetPlacementZone() const { return m_placementZoneId; }

        /// @brief Looks for the zone the areas of this world model and its children define at a point.
        /// @param point The point in world space.
        /// @param hit Improved if an area with a smaller volume holds the point. @see FindWorldModelZone
        void FindZone(const Vector3& point, WorldModelZoneHit& hit) const;

        /// @brief Gets the ambient color for the current camera position.
        /// @param camera The camera to check.
        /// @return The ambient color as ARGB.
        uint32 GetAmbientColorAtCamera(const Camera& camera) const;

        /// @brief Destroys all scene objects created by this instance.
        /// Call this before destroying the instance to ensure proper cleanup.
        /// @param scene The scene to destroy objects in.
        void Destroy(Scene& scene);

        /// @brief Enables hardware-instanced batching of this instance's geometry.
        /// @details Modular world models repeat the same module mesh many times per room. With
        ///          batching on, every placement sharing a room, mesh, submesh and material is drawn
        ///          in one instanced draw call instead of one per placement, and collision moves to
        ///          dedicated proxies. Placements that cannot be batched (skinned meshes, meshes
        ///          without index data, materials with no compiled instanced shader variant, and
        ///          meshes placed only once) keep the ordinary per-entity path.
        ///
        ///          Off by default so both editors keep the per-entity path: the world editor picks
        ///          world models by hitting a child entity, and the transform gizmo needs those
        ///          entities to exist.
        /// @param enable Whether to batch. Must be set before the instance is attached to a scene
        ///        node - geometry is created on first attach, and this has no effect afterwards.
        void SetBatchingEnabled(const bool enable) { m_batchingEnabled = enable; }

        /// @brief Gets whether hardware-instanced batching is enabled. @see SetBatchingEnabled
        [[nodiscard]] bool IsBatchingEnabled() const { return m_batchingEnabled; }

        /// @brief Enables merging each group's static geometry into a few large meshes.
        /// @details A group's mesh references are baked into world model space and concatenated per
        ///          material, the way WoW world model groups ship their geometry: one draw per group and
        ///          material instead of one per placement. Small placements (IsWorldModelDetail) go into
        ///          a separate detail chunk that casts no shadow. Each material is only drawn as far as its
        ///          placements can be made out (GetPropViewDistance). The merged meshes are built once per world model and shared by every
        ///          instance of it. Collision keeps the per-mesh collision trees through proxies.
        ///
        ///          Takes precedence over batching. Meant for the client and the world editor; the world
        ///          model editor keeps every placement separate so it can be moved.
        ///
        ///          Outdoor groups (IsClusteredGroup) are not merged per group: the top-level instance
        ///          merges them, together with those of every nested child, per WorldModelClusterSize cell.
        /// @param enable Whether to merge. Like batching, must be set before the instance is attached.
        void SetMergingEnabled(const bool enable) { m_mergingEnabled = enable; }

        /// @brief Gets whether geometry merging is enabled. @see SetMergingEnabled
        [[nodiscard]] bool IsMergingEnabled() const { return m_mergingEnabled; }

        /// @brief Whether a mesh's geometry can be merged: no skeleton, and every submesh has index
        ///        data and its own vertex data in the standard static mesh vertex layout.
        static bool CanMergeMesh(const Mesh& mesh);

        /// @brief Builds (or finds) the merged geometry of a world model without instantiating it.
        /// @details Lets a streaming caller do the merge in steps of its own, so instantiating the model
        ///          later only creates entities. Loads the model's meshes if they are not loaded yet. A
        ///          merge left unfinished is completed by the next call, or by the first instance.
        /// @param maxGroups How many more groups to merge in this call (at least one).
        /// @return A handle that keeps the merged geometry alive while held, once every group is merged;
        ///         null while groups remain, or for a null model.
        static std::shared_ptr<const void> PrewarmMergedGeometry(const WorldModelPtr& model, size_t maxGroups = std::numeric_limits<size_t>::max());

        /// @brief Builds (or finds) the outdoor cluster geometry of a top-level world model, without
        ///        instantiating it. @see IsClusteredGroup
        /// @details The clusters cover the clustered groups of the model and of every child world model it
        ///          nests, so the child models are loaded as well. Like PrewarmMergedGeometry, a streaming
        ///          caller can build them a few groups per call.
        /// @param maxGroups How many more groups to merge in this call (at least one).
        /// @return A handle that keeps the cluster geometry alive while held, once every group is merged;
        ///         null while groups remain, or for a null model.
        /// @param outWaiting If not null, receives whether there is nothing to do before the executor has run what
        ///        it was given (see SetMergeExecutor), so calling again at once is of no use.
        static std::shared_ptr<const void> PrewarmClusterGeometry(const WorldModelPtr& model, size_t maxGroups = std::numeric_limits<size_t>::max(), bool* outWaiting = nullptr);

        /// @brief Runs a job on another thread. Jobs have to run one after the other, in order.
        using MergeExecutor = std::function<void(std::function<void()>)>;

        /// @brief Lets PrewarmClusterGeometry merge on another thread, as the houses of a town take seconds.
        /// @details Without one (the default: editor, tools, tests) everything is merged on the calling thread. Merges
        ///          under way start over when the executor changes, so jobs that never ran do no harm.
        static void SetMergeExecutor(MergeExecutor executor);

        /// @brief Whether merging puts a group's geometry into the outdoor clusters of the top-level
        ///        instance instead of a mesh of its own.
        /// @details True for groups that are not rooms: not flagged interior and without containment
        ///          volumes. Outside a world model those are only frustum culled, so merging them per area
        ///          loses no culling, while merging them per group costs a draw per group and material.
        ///          Groups flagged AlwaysDraw are left out, since the clusters vanish with the outdoors
        ///          when the camera is in a room.
        static bool IsClusteredGroup(const WorldModelGroup& group);

        /// @brief Gets the number of outdoor cluster entities this instance draws. Only top-level
        ///        instances with merging enabled have any. Zero until attached.
        [[nodiscard]] size_t GetClusterEntityCount() const { return m_clusterRenderables.size(); }

        /// @brief Appends the meshes an instance of the model loads for itself: the visible mesh
        ///        references of its groups and the doodads of its default set. Child world models and
        ///        prop kits are not followed; their callers collect them separately.
        /// @details Lets a streaming caller load the meshes one at a time ahead of instantiating.
        static void CollectMeshDependencies(const WorldModel& model, std::vector<String>& outMeshPaths);

        /// @brief Sets how many bytes of merged geometry no instance uses any more are kept around.
        /// @details By default (0) merged geometry dies with the last instance using it, so a world
        ///          model that streams out and back in is merged again, GPU readbacks included. The
        ///          client keeps recently released geometry up to this budget, evicting the least
        ///          recently used first. Editors keep 0: they change world models in place.
        static void SetMergedGeometryRetention(size_t bytes);

        /// @brief Gets the number of child world model instances created from the model's child
        ///        references. Zero until the instance has been attached to a scene node.
        [[nodiscard]] size_t GetChildInstanceCount() const { return m_childInstances.size(); }

        /// @brief Gets a child world model instance by index, or null when out of range.
        [[nodiscard]] WorldModelInstance* GetChildInstance(size_t index) const;

        /// @brief Sets the prop kits dressing this instance, in application order.
        /// @details Kits are shared assets: several instances may hold the same PropKitPtr. Before
        ///          the instance is attached the kits are only stored, and are realized on first attach
        ///          after the doodads and before the child instances. Once geometry exists, the kit
        ///          content (props, their batches and collision, and kit lights) is cleared and
        ///          rebuilt; the shell, doodads, model lights and child instances are left alone.
        /// @param kits The kits to apply. Null entries are ignored.
        void SetPropKits(std::vector<PropKitPtr> kits);

        /// @brief Gets the prop kits applied to this instance.
        [[nodiscard]] const std::vector<PropKitPtr>& GetPropKits() const { return m_kits; }

        /// @brief Gets the number of realized kit props, counting per-prop entities plus instances
        ///        drawn through instanced batches. Zero until the instance has been attached.
        [[nodiscard]] size_t GetKitPropInstanceCount() const;

        /// @brief Gets the number of scene lights created from the applied kits.
        [[nodiscard]] size_t GetKitLightCount() const;

        /// @brief Gets the number of particle systems created from particle system references
        ///        (.hpar paths) among the mesh references, active doodads and kit props.
        [[nodiscard]] size_t GetParticleSystemCount() const { return m_particleInstances.size(); }

        /// @brief Gets the room a realized kit prop was derived into.
        /// @param index Index of the prop among all visible props of all kits, in kit order.
        /// @return The group index, or -1 when the prop lies in no room (so it is never culled) or
        ///         the index is out of range.
        [[nodiscard]] int32 GetKitPropGroup(size_t index) const;

        /// @brief Appends the sound emitters of every mesh this instance places, in world space:
        ///        the group mesh references, the doodads of the active sets, the kit props and,
        ///        recursively, the child world models.
        /// @details Walks the model data rather than the scene, so it gives the same result whether
        ///          the geometry is batched, merged or one entity per mesh. Meaningful once the
        ///          instance is attached, because the placement transform comes from its node.
        void CollectSoundEmitters(std::vector<PlacedSoundEmitter>& out) const;

        /// @brief Deepest nesting of child world models that is instantiated. A town that places
        ///        buildings that place props is depth 2; anything this deep is a content mistake.
        static constexpr uint32 MaxChildDepth = 8;

    public:
        /// @brief Whether a mesh may be drawn through the instanced path at all.
        /// @param mesh The mesh to test.
        /// @return True when every submesh can be instanced.
        static bool CanBatchMesh(const Mesh& mesh);

        /// @brief Whether a material has a compiled instanced vertex shader variant.
        /// @details Without one the device warns once and draws nothing at all, so this is checked
        ///          up front and the affected placements fall back to entities.
        /// @param material The material to test.
        /// @return True when the material can be used for an instanced draw.
        static bool MaterialSupportsInstancing(const MaterialPtr& material);

    public:
        // MovableObject overrides
        
        /// @copydoc MovableObject::GetMovableType
        const String& GetMovableType() const override;
        
        /// @copydoc MovableObject::GetBoundingBox
        const AABB& GetBoundingBox() const override;
        
        /// @copydoc MovableObject::GetBoundingRadius
        float GetBoundingRadius() const override;
        
        /// @copydoc MovableObject::VisitRenderables
        void VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables) override;
        
        /// @copydoc MovableObject::PopulateRenderQueue
        void PopulateRenderQueue(RenderQueue& renderQueue) override;

        /// @copydoc MovableObject::NotifyAttachmentChanged
        void NotifyAttachmentChanged(Node* parent, bool isTagPoint = false) override;

        /// @copydoc MovableObject::SetVisible
        /// @details Propagates to the nested child world model instances.
        void SetVisible(bool visible) override;

        /// @copydoc MovableObject::NotifyMoved
        /// @details Batched instance matrices are world-space, so they have to be rebuilt whenever
        ///          the placement transform changes. This only flags them; the rebuild happens in
        ///          RefreshBatchTransforms during the next culling update.
        void NotifyMoved() override;

        /// @brief Updates portal culling visibility for all child entities.
        /// This should be called before the scene's FindVisibleObjects to ensure
        /// child entity visibility is set correctly before octree traversal.
        /// @param camera The camera to use for visibility calculations.
        /// @param cameraFrustum The camera's frustum (PortalFrustum::FromCamera), the same for all instances.
        /// @param outsideView When the camera stands in an interior room of another world model, what
        ///        that room lets it see of the outside: this instance then only shows the groups whose
        ///        bounds lie in one of those frustums. Null when nothing restricts the view.
        void UpdatePortalCulling(Camera& camera, const PortalFrustum& cameraFrustum, const PortalInteriorView* outsideView = nullptr);

        /// @brief Checks whether the camera stands in one of this world model's interior rooms.
        /// @param cameraFrustum The camera's frustum (PortalFrustum::FromCamera), the same for all instances.
        /// @param outView Receives what the room lets the camera see of the outside.
        /// @return True when the camera is in an interior room of this instance.
        bool DetectInteriorView(const PortalFrustum& cameraFrustum, PortalInteriorView& outView) const;

    private:
        /// @brief One instanced draw call plus the data needed to rebuild its world matrices.
        struct BatchEntry
        {
            WorldModelBatchPtr batch;

            /// @brief Node the batch hangs off. Always identity - see WorldModelBatch.
            SceneNode* node { nullptr };

            /// @brief Placements relative to the world model, composed against the placement node's
            ///        derived transform by ComposeWorldTransform.
            std::vector<WorldModelPlacementInput> placements;

            /// @brief Room this batch belongs to, or WorldModelNoGroup when it is never culled.
            size_t groupIndex { WorldModelNoGroup };

            /// @brief Submesh this batch draws. Every submesh of a mesh gets its own batch holding
            ///        the same placements, so counting placements must only look at submesh 0.
            size_t submeshIndex { 0 };
        };

        /// @brief Collision geometry for placements whose entities were replaced by a batch.
        struct CollisionEntry
        {
            /// @brief The collision proxy. Never gated by portal visibility.
            std::shared_ptr<InstancedMeshCollision> collision;

            /// @brief Node the proxy hangs off. Always identity, like the batch nodes.
            SceneNode* node { nullptr };

            /// @brief Mesh whose collision tree every instance shares.
            MeshPtr mesh;

            /// @brief Material override used to resolve surface types, or null for the mesh's own.
            MaterialPtr materialOverride;

            /// @brief Placements relative to the world model.
            std::vector<WorldModelPlacementInput> placements;
        };

        /// @brief One per-placement entity of a doodad or kit prop.
        struct DoodadInstance
        {
            Entity* entity { nullptr };
            SceneNode* node { nullptr };

            /// @brief Index of the room this doodad sits in, or -1 for "in no room".
            /// @details Derived by point-in-group testing at load time. WorldModelGroup::GetDoodadRefs()
            ///          exists but is never populated by the serializer or the editor, so it cannot be
            ///          used for this.
            int32 groupIndex { -1 };
        };

        /// @brief One scene light created from a world model or kit light.
        struct LightInstance
        {
            Light* light { nullptr };
            SceneNode* node { nullptr };
        };

        /// @brief Creates the renderable geometry for a group.
        /// @param groupIndex The group index to create geometry for.
        /// @param scene The scene to create entities in.
        void CreateGroupGeometry(size_t groupIndex, Scene& scene);

        /// @brief Creates one scene node plus entity for a single mesh reference.
        /// @details The per-placement path, shared by unbatched rendering and by placements that
        ///          batching had to demote.
        /// @param groupIndex Index of the group the reference belongs to.
        /// @param refIndex Index of the reference within that group.
        /// @param scene The scene to create the entity in.
        void CreateMeshRefEntity(size_t groupIndex, size_t refIndex, Scene& scene);

        /// @brief Builds instanced batches, demoted entities and collision proxies for all groups.
        /// @param scene The scene to create objects in.
        void BuildBatchedGeometry(Scene& scene);

        /// @brief Builds merged group meshes, their entities, fallback entities and collision proxies.
        /// @param scene The scene to create objects in.
        void BuildMergedGeometry(Scene& scene);

        /// @brief Rebuilds and re-uploads instance matrices when the placement transform changed.
        /// @details Cheap no-op unless something marked the batches dirty. Must run on the main
        ///          thread, and never from PrepareRenderOperation or PreRender: Scene::RenderSingleObject
        ///          captures the render operation before PreRender runs, so touching GPU buffers there
        ///          would hand the draw a buffer that no longer matches.
        void RefreshBatchTransforms();

        /// @brief Destroys all batches and collision proxies.
        /// @param scene The scene to destroy objects in (can be null).
        void ClearBatches(Scene* scene);

        /// @brief Finds the innermost group containing a point in world model local space.
        /// @param localPoint The point to test, in world model local space.
        /// @return The group index, or -1 when the point lies in no group.
        [[nodiscard]] int32 FindGroupContaining(const Vector3& localPoint) const;

        /// @brief Whether a group is currently visible according to the last portal culling pass.
        [[nodiscard]] bool IsGroupVisible(int32 groupIndex) const;

        /// @brief Builds the mesh-facts lookup the bucketer uses, backed by the mesh manager.
        [[nodiscard]] WorldModelMeshLookup MakeMeshLookup();

        /// @brief Creates m_batchRootNode if it does not exist yet.
        /// @param scene The scene to create the node in.
        void EnsureBatchRootNode(Scene& scene);

        /// @brief Creates one batch renderable for a bucket and appends it to the given list.
        /// @param scene The scene to create the batch in.
        /// @param bucket The bucket to realize.
        /// @param target The list to append the resulting entry to.
        /// @return True when a batch was created; false when the bucket must fall back to per-placement
        ///         renderables and be excluded from the collision pass.
        bool CreateBatch(Scene& scene, const WorldModelBucket& bucket, std::vector<BatchEntry>& target);

        /// @brief Creates one collision proxy per mesh and material override across all buckets.
        /// @param scene The scene to create the proxies in.
        /// @param buckets The buckets whose placements need collision.
        /// @param target The list to append the resulting proxies to.
        void BuildCollisionProxies(Scene& scene, const std::vector<WorldModelBucket>& buckets, std::vector<CollisionEntry>& target);

        /// @brief Rebuilds the world transforms of one collision proxy list.
        /// @param entries The proxies to rebuild.
        /// @param parentPosition Derived position of the placement node.
        /// @param parentOrientation Derived orientation of the placement node.
        /// @param parentScale Derived scale of the placement node.
        void RefreshCollisionProxies(
            std::vector<CollisionEntry>& entries,
            const Vector3& parentPosition,
            const Quaternion& parentOrientation,
            const Vector3& parentScale);

        /// @brief Gets the placement node's derived transform, or identity when unattached.
        /// @param outPosition Receives the derived position.
        /// @param outOrientation Receives the derived orientation.
        /// @param outScale Receives the derived scale.
        void GetPlacementTransform(Vector3& outPosition, Quaternion& outOrientation, Vector3& outScale) const;

        /// @brief Destroys one collision proxy list.
        /// @param entries The proxies to destroy.
        /// @param scene The scene to destroy nodes in (can be null).
        void DestroyCollisionProxies(std::vector<CollisionEntry>& entries, Scene* scene);

        /// @brief Destroys one batch list.
        /// @param entries The batches to destroy.
        /// @param scene The scene to destroy nodes in (can be null).
        void DestroyBatches(std::vector<BatchEntry>& entries, Scene* scene);

        /// @brief Logs a one-off warning that a material cannot be instanced.
        /// @param materialName Name of the offending material.
        void WarnMissingInstancedVariant(const String& materialName);

        /// @brief Smallest number of placements worth turning into an instanced draw.
        /// @details One instanced draw of one instance is still one draw call, so a lone placement
        ///          gains nothing while costing an instance buffer, a dependency on the material's
        ///          instanced shader variant, and a collision proxy that has to reproduce what the
        ///          entity gave for free. Deliberately a constant rather than a cvar.
        static constexpr size_t kMinInstancesPerBatch = 2;

        /// @brief Mesh facts cache backing MakeMeshLookup for the lifetime of one build.
        std::map<String, WorldModelMeshFacts> m_meshFactsCache;

        /// @brief Source of unique collision proxy names across both proxy lists.
        size_t m_collisionProxyCounter { 0 };

        /// @brief Source of unique batch names across both batch lists. Shared rather than per-list,
        ///        so a mesh-ref batch and a doodad batch cannot end up with the same name.
        size_t m_batchNameCounter { 0 };

        /// @brief Realizes placements as instanced batches, collision proxies and per-placement entities.
        /// @details Shared by doodads and kit props. Every transform and material override is taken
        ///          from the placement itself. With batching enabled, placements whose material
        ///          override has no instanced variant, singletons and buckets that fail to batch fall
        ///          back to per-placement entities.
        /// @param scene The scene to create objects in.
        /// @param placements The placements to realize, relative to the world model.
        /// @param instances Receives the per-placement entities.
        /// @param batches Receives the instanced batches.
        /// @param proxies Receives the collision proxies of the batched placements.
        void RealizePlacements(Scene& scene, const std::vector<WorldModelPlacementInput>& placements,
            std::vector<DoodadInstance>& instances, std::vector<BatchEntry>& batches, std::vector<CollisionEntry>& proxies);

        /// @brief Creates one scene light from a world model light and appends it to a list.
        /// @details Ambient lights are skipped. Lights appended to m_kitLightInstances get a distinct
        ///          name prefix so they never collide with the model's own lights.
        /// @param scene The scene to create the light in.
        /// @param light The light description, relative to the world model.
        /// @param target The list to append the created light to.
        void CreateLightFrom(Scene& scene, const WorldModelLight& light, std::vector<LightInstance>& target);

        /// @brief Realizes the props and lights of every applied kit.
        /// @param scene The scene to create objects in.
        void CreateKitContent(Scene& scene);

        /// @brief Destroys every object created for the applied kits.
        /// @param scene The scene to destroy objects in (can be null).
        void ClearKitContent(Scene* scene);

        /// @brief Destroys a list of per-placement entities and their nodes.
        /// @param instances The entities to destroy.
        /// @param scene The scene to destroy objects in (can be null).
        static void DestroyPlacementEntities(std::vector<DoodadInstance>& instances, Scene* scene);

        /// @brief Destroys a list of scene lights and their nodes.
        /// @param lights The lights to destroy.
        /// @param scene The scene to destroy objects in (can be null).
        static void DestroyLightInstances(std::vector<LightInstance>& lights, Scene* scene);

        /// @brief Creates doodad entities for the current doodad set.
        /// @param scene The scene to create entities in.
        void CreateDoodads(Scene& scene);

        /// @brief Gets the indices of the doodads that are placed: the global set 0 plus the
        ///        active set, skipping indices out of range or without a valid name.
        [[nodiscard]] std::vector<uint32> GetActiveDoodadIndices() const;

        /// @brief Creates lights from the world model.
        /// @param scene The scene to create lights in.
        void CreateLights(Scene& scene);

        /// @brief Clears all doodad entities.
        /// @param scene The scene to destroy entities in (can be null).
        void ClearDoodads(Scene* scene);

        /// @brief Clears all lights.
        /// @param scene The scene to destroy lights in (can be null).
        void ClearLights(Scene* scene);

        /// @brief Creates one looping particle system per particle system reference (.hpar path) among
        ///        the visible mesh references, the active doodads and the visible kit props.
        /// @details Recreates all of them, so it is called again whenever doodads or kits change. The
        ///          geometry paths skip these references; FlattenWorldModelExtras reports the same set.
        /// @param scene The scene to create the particle systems in.
        void CreateParticleSystems(Scene& scene);

        /// @brief Destroys all particle systems created by CreateParticleSystems.
        /// @param scene The scene to destroy them in (can be null).
        void ClearParticleSystems(Scene* scene);

        /// @brief Clears all geometry.
        /// @param scene The scene to destroy entities in (can be null).
        void ClearGeometry(Scene* scene);

        /// @brief Creates one nested instance per visible child reference of the world model.
        /// @details Each child hangs off its own scene node below this instance's placement node,
        ///          carrying the reference's local transform, so it follows the parent wherever it is
        ///          moved. Children are full instances: they register with the scene, run their own
        ///          portal culling and build their own batches, doodads, lights and collision.
        ///          References that would nest a world model inside itself are skipped.
        /// @param scene The scene to create the children in.
        void CreateChildInstances(Scene& scene);

        /// @brief Destroys all nested child instances and their scene nodes.
        /// @param scene The scene to destroy objects in (can be null).
        void ClearChildInstances(Scene* scene);

    private:
        WorldModelPtr m_worldModel;
        uint32 m_activeDoodadSet;
        bool m_geometryCreated;

        /// @brief Zone of the areas which name none themselves (0 = none).
        uint32 m_placementZoneId { 0 };
        
        AABB m_worldBoundingBox;
        float m_boundingRadius;
        
        // Mesh visualization within a group
        struct MeshVisualization
        {
            std::shared_ptr<Mesh> mesh;
            Entity* entity { nullptr };
            SceneNode* node { nullptr };
        };

        // Group renderables
        struct GroupRenderable
        {
            size_t groupIndex { 0 };
            std::vector<MeshVisualization> meshVisualizations;
        };
        std::vector<GroupRenderable> m_groupRenderables;

        /// @brief Outdoor cluster entities: the clustered groups of this instance and of every nested
        ///        child, merged per cell. Only a top-level instance with merging enabled has any. Cells
        ///        share their buffers, so all of them are in the space of the placement node.
        std::vector<MeshVisualization> m_clusterRenderables;

        /// @brief Hides everything of this instance but lights and particles while something else is in front of all of
        ///        it. The clusters of a model that is larger than a cell have a volume of their own each.
        std::shared_ptr<OcclusionVolume> m_partsOcclusionVolume;

        /// @brief Gets m_partsOcclusionVolume and creates it with the first call.
        [[nodiscard]] const std::shared_ptr<OcclusionVolume>& GetPartsOcclusionVolume(Scene& scene);

        /// @brief Cluster geometry shared with every other instance of the same top-level model.
        std::shared_ptr<const struct WorldModelClusterGeometry> m_clusterGeometry;

        /// @brief Builds the outdoor cluster entities. Top-level instances only.
        /// @param scene The scene to create them in.
        void BuildClusterGeometry(Scene& scene);

        /// @brief Shows or hides the cluster entities for this frame's portal culling.
        /// @param interiorView Doors the camera looks through from inside a room, or null when the camera
        ///        is outside every room: then every cluster is shown and the octree does the culling.
        void UpdateClusterVisibility(const PortalInteriorView* interiorView);

        std::vector<DoodadInstance> m_doodadInstances;

        std::vector<BatchEntry> m_batches;
        std::vector<BatchEntry> m_doodadBatches;
        std::vector<CollisionEntry> m_collisionProxies;

        /// @brief Collision for batched doodads. Separate from m_collisionProxies because changing
        ///        the active doodad set rebuilds the doodads only, and must not disturb the mesh
        ///        references' collision.
        std::vector<CollisionEntry> m_doodadCollisionProxies;

        /// @brief Parent of every batch and collision node. Never given a transform, because both
        ///        store world-space data that the scene graph must not transform a second time.
        SceneNode* m_batchRootNode { nullptr };

        bool m_batchingEnabled { false };
        bool m_mergingEnabled { false };

        /// @brief Merged geometry of this instance's world model, shared with every other instance of
        ///        the same model. Held so the meshes outlive any one instance.
        std::shared_ptr<const struct WorldModelMergedGeometry> m_mergedGeometry;
        bool m_batchesDirty { true };
        Matrix4 m_lastBatchTransform { Matrix4::Identity };

        /// @brief Materials already reported as lacking an instanced variant, so the warning is
        ///        logged once per material rather than once per batch.
        std::set<String> m_warnedInstancingMaterials;

        std::vector<LightInstance> m_lightInstances;

        /// @brief One particle system created from a particle system reference.
        struct ParticleInstance
        {
            ParticleSystem* system { nullptr };
            SceneNode* node { nullptr };
        };

        /// @brief Particle systems of mesh references, doodads and kit props that name a .hpar file.
        std::vector<ParticleInstance> m_particleInstances;

        /// @brief Counts particle systems ever created, so recreated ones never reuse a scene name.
        uint32 m_particleCounter { 0 };

        /// @brief Prop kits applied to this instance, in application order. Shared with other
        ///        instances, never modified here.
        std::vector<PropKitPtr> m_kits;

        /// @brief Per-prop entities of kit props that were not batched.
        std::vector<DoodadInstance> m_kitInstances;

        /// @brief Instanced batches of kit props.
        std::vector<BatchEntry> m_kitBatches;

        /// @brief Collision for batched kit props. Separate from the other proxy lists so changing
        ///        the kits rebuilds only the kit content.
        std::vector<CollisionEntry> m_kitCollisionProxies;

        /// @brief Scene lights created from kit lights.
        std::vector<LightInstance> m_kitLightInstances;

        /// @brief Derived room of every realized kit prop in kit order, or -1 for "in no room".
        std::vector<int32> m_kitPropGroups;

        // Nested world models created from the model's child references
        struct ChildInstance
        {
            std::unique_ptr<WorldModelInstance> instance;
            SceneNode* node { nullptr };
        };
        std::vector<ChildInstance> m_childInstances;

        /// @brief World models above this instance in the nesting chain, outermost first. Used to
        ///        refuse child references that would recurse forever.
        std::vector<const WorldModel*> m_ancestors;

        // Visibility state (updated each frame)
        mutable std::vector<int32> m_visibleGroups;

        /// @brief Whether the last culling update found the whole model out of view from outdoors. Nothing changes
        ///        then until it comes into view: its outdoor parts stay shown, since they cast shadows into the view.
        bool m_culledOutOfView { false };

        /// @brief Gets the boxes around the model for the transform, from the last call if nothing changed.
        [[nodiscard]] const WorldModelCullBounds& GetCullBounds(const Matrix4& modelToWorld) const;

        mutable WorldModelCullBounds m_cullBounds;
        mutable Matrix4 m_cullBoundsTransform;
        mutable bool m_cullBoundsValid { false };
        mutable int32 m_currentGroup;

        static const String s_movableType;
    };

    typedef std::shared_ptr<WorldModelInstance> WorldModelInstancePtr;
}
