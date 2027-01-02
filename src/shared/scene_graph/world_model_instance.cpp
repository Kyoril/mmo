// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_model_instance.h"
#include "scene.h"
#include "scene_node.h"
#include "entity.h"
#include "camera.h"
#include "render_queue.h"
#include "mesh.h"
#include "mesh_manager.h"
#include "sub_mesh.h"
#include "material_manager.h"
#include "light.h"
#include "particle_emitter.h"
#include "particle_emitter_serializer.h"
#include "world_model_flatten.h"
#include "world_model_manager.h"
#include "log/default_log_levels.h"
#include "assets/asset_registry.h"
#include "base/profiler.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace mmo
{
    // Note on WorldModelDoodad::color: it is deliberately NOT applied as a per-instance tint here.
    // The per-entity path has never read it, the only writer in the editor emits 0xFFFFFFFF (which
    // is identical under every channel order, so the documented BGRA layout is unverifiable from
    // content), and applying it only on the batched path would make two identical props render
    // differently depending on whether batching happened to demote one of them. Settle the channel
    // order against the exporter first, then apply it on both paths at once.

    const String WorldModelInstance::s_movableType = "WorldModelInstance";

    WorldModelInstance::WorldModelInstance(const String& name, WorldModelPtr worldModel)
        : MovableObject(name)
        , m_worldModel(std::move(worldModel))
        , m_activeDoodadSet(0)
        , m_boundingRadius(0.0f)
        , m_currentGroup(-1)
        , m_geometryCreated(false)
    {
        if (m_worldModel)
        {
            m_worldBoundingBox = m_worldModel->GetBoundingBox();
            m_boundingRadius = m_worldBoundingBox.GetExtents().GetLength();

            // Note: Geometry is created when attached to a scene node
            // in NotifyAttachmentChanged, because we need access to the Scene
        }
    }

    WorldModelInstance::~WorldModelInstance()
    {
        // Get scene from parent node if available
        Scene* scene = nullptr;
        if (m_parentNode)
        {
            auto* sceneNode = dynamic_cast<SceneNode*>(m_parentNode);
            if (sceneNode)
            {
                scene = &sceneNode->GetScene();
            }
        }

        // Fall back to the scene this instance was registered with. Teardown only destroys nodes when
        // it has a scene, so without this an instance destroyed after being detached would orphan its
        // batch root and every batch and collision node under it - and unlike the per-placement nodes,
        // that root is one extra leaked node per world model instance.
        if (!scene)
        {
            scene = m_scene;
        }

        // Unregister from scene before destruction
        if (scene)
        {
            scene->UnregisterWorldModelInstance(this);
        }

        ClearChildInstances(scene);
        ClearGeometry(scene);
        ClearDoodads(scene);
        ClearKitContent(scene);
        ClearLights(scene);
        ClearParticleSystems(scene);
    }

    void WorldModelInstance::ClearGeometry(Scene* scene)
    {
        // Clean up entities and nodes
        for (auto& groupRenderable : m_groupRenderables)
        {
            for (auto& meshViz : groupRenderable.meshVisualizations)
            {
                if (meshViz.entity && meshViz.node)
                {
                    meshViz.node->DetachObject(*meshViz.entity);
                }
                
                if (scene)
                {
                    if (meshViz.entity)
                    {
                        scene->DestroyEntity(*meshViz.entity);
                    }
                    if (meshViz.node)
                    {
                        scene->DestroySceneNode(*meshViz.node);
                    }
                }
                
                meshViz.entity = nullptr;
                meshViz.node = nullptr;
            }
            groupRenderable.meshVisualizations.clear();
        }
        m_groupRenderables.clear();

        for (auto& viz : m_clusterRenderables)
        {
            if (viz.entity && viz.node)
            {
                viz.node->DetachObject(*viz.entity);
            }

            if (scene)
            {
                if (viz.entity)
                {
                    scene->DestroyEntity(*viz.entity);
                }
                if (viz.node)
                {
                    scene->DestroySceneNode(*viz.node);
                }
            }
        }
        m_clusterRenderables.clear();
        m_clusterGeometry.reset();

        ClearBatches(scene);
        m_mergedGeometry.reset();

        m_geometryCreated = false;
    }

    void WorldModelInstance::CollectMeshDependencies(const WorldModel& model, std::vector<String>& outMeshPaths)
    {
        for (size_t groupIndex = 0; groupIndex < model.GetGroupCount(); ++groupIndex)
        {
            const WorldModelGroup* group = model.GetGroup(groupIndex);
            if (!group)
            {
                continue;
            }

            for (const WorldModelMeshRef& meshRef : group->GetMeshRefs())
            {
                if (meshRef.visible && !meshRef.meshPath.empty() && !IsParticleSystemPath(meshRef.meshPath))
                {
                    outMeshPaths.push_back(meshRef.meshPath);
                }
            }
        }

        // The default doodad set, the one CreateDoodads always loads
        const auto& doodadSets = model.GetDoodadSets();
        const auto& doodads = model.GetDoodads();
        const auto& doodadNames = model.GetDoodadNames();
        if (!doodadSets.empty())
        {
            for (uint32 i = 0; i < doodadSets[0].count; ++i)
            {
                const uint32 doodadIndex = doodadSets[0].startIndex + i;
                if (doodadIndex < doodads.size() && doodads[doodadIndex].nameIndex < doodadNames.size() &&
                    !IsParticleSystemPath(doodadNames[doodads[doodadIndex].nameIndex]))
                {
                    outMeshPaths.push_back(doodadNames[doodads[doodadIndex].nameIndex]);
                }
            }
        }
    }

    WorldModelInstance* WorldModelInstance::GetChildInstance(const size_t index) const
    {
        return index < m_childInstances.size() ? m_childInstances[index].instance.get() : nullptr;
    }

    void WorldModelInstance::CreateChildInstances(Scene& scene)
    {
        if (!m_worldModel || m_worldModel->GetChildRefs().empty())
        {
            return;
        }

        if (m_ancestors.size() >= MaxChildDepth)
        {
            WLOG("World model instance '" << m_name << "' is nested " << m_ancestors.size() << " levels deep, not instantiating its child world models");
            return;
        }

        std::vector<const WorldModel*> chain = m_ancestors;
        chain.push_back(m_worldModel.get());

        const auto& childRefs = m_worldModel->GetChildRefs();
        for (size_t i = 0; i < childRefs.size(); ++i)
        {
            const WorldModelChildRef& childRef = childRefs[i];
            if (!childRef.visible || childRef.wmoPath.empty())
            {
                continue;
            }

            WorldModelPtr childModel = WorldModelManager::Get().Load(childRef.wmoPath);
            if (!childModel)
            {
                continue;
            }

            if (std::find(chain.begin(), chain.end(), childModel.get()) != chain.end())
            {
                WLOG("World model instance '" << m_name << "': child reference '" << childRef.name << "' (" << childRef.wmoPath << ") would nest a world model inside itself, skipped");
                continue;
            }

            ChildInstance child;
            const String childName = m_name + "_child" + std::to_string(i);

            child.node = &scene.CreateSceneNode(childName);
            child.node->SetPosition(childRef.position);
            child.node->SetOrientation(childRef.rotation);
            child.node->SetScale(childRef.scale);
            if (m_parentNode)
            {
                static_cast<SceneNode*>(m_parentNode)->AddChild(*child.node);
            }
            else
            {
                scene.GetRootSceneNode().AddChild(*child.node);
            }

            // Everything that has to be decided before the first attach, because geometry is built then
            child.instance = std::make_unique<WorldModelInstance>(childName, std::move(childModel));
            child.instance->m_ancestors = chain;
            child.instance->m_placementZoneId = m_placementZoneId;
            child.instance->SetQueryFlags(GetQueryFlags());
            child.instance->SetBatchingEnabled(m_batchingEnabled);
            child.instance->SetMergingEnabled(m_mergingEnabled);
            child.instance->SetVisible(IsVisible());
            child.node->AttachObject(*child.instance);

            m_childInstances.push_back(std::move(child));
        }
    }

    void WorldModelInstance::SetVisible(const bool visible)
    {
        MovableObject::SetVisible(visible);

        for (const auto& child : m_childInstances)
        {
            if (child.instance)
            {
                child.instance->SetVisible(visible);
            }
        }
    }

    void WorldModelInstance::ClearChildInstances(Scene* scene)
    {
        for (auto& child : m_childInstances)
        {
            if (!child.instance)
            {
                continue;
            }

            if (scene)
            {
                child.instance->Destroy(*scene);
            }

            if (child.node)
            {
                child.node->DetachObject(*child.instance);
                if (scene)
                {
                    scene->DestroySceneNode(*child.node);
                }
            }

            child.instance.reset();
            child.node = nullptr;
        }

        m_childInstances.clear();
    }

    void WorldModelInstance::SetActiveDoodadSet(uint32 setIndex)
    {
        if (m_activeDoodadSet != setIndex)
        {
            m_activeDoodadSet = setIndex;
            
            // Re-create doodads if we have a scene (geometry was already created)
            if (m_geometryCreated && m_parentNode)
            {
                auto* sceneNode = dynamic_cast<SceneNode*>(m_parentNode);
                if (sceneNode)
                {
                    ClearDoodads(&sceneNode->GetScene());
                    CreateDoodads(sceneNode->GetScene());
                    CreateParticleSystems(sceneNode->GetScene());
                }
            }
        }
    }

    void WorldModelInstance::SetPropKits(std::vector<PropKitPtr> kits)
    {
        m_kits = std::move(kits);

        // Before the first attach the kits are only stored; NotifyAttachmentChanged realizes them.
        if (m_geometryCreated && m_parentNode)
        {
            auto* sceneNode = dynamic_cast<SceneNode*>(m_parentNode);
            if (sceneNode)
            {
                ClearKitContent(&sceneNode->GetScene());
                CreateKitContent(sceneNode->GetScene());
                CreateParticleSystems(sceneNode->GetScene());
            }
        }
    }

    size_t WorldModelInstance::GetKitPropInstanceCount() const
    {
        size_t count = m_kitInstances.size();
        for (const auto& entry : m_kitBatches)
        {
            // One batch per submesh, all holding the same placements
            if (entry.batch && entry.submeshIndex == 0)
            {
                count += entry.placements.size();
            }
        }

        return count;
    }

    size_t WorldModelInstance::GetKitLightCount() const
    {
        return m_kitLightInstances.size();
    }

    int32 WorldModelInstance::GetKitPropGroup(const size_t index) const
    {
        return index < m_kitPropGroups.size() ? m_kitPropGroups[index] : -1;
    }

    int32 WorldModelInstance::DetermineCurrentGroup(const Camera& camera) const
    {
        if (!m_worldModel)
        {
            return -1;
        }

        // Get camera position in world model local space
        Vector3 localCameraPos = camera.GetDerivedPosition();
        
        if (m_parentNode)
        {
            // Transform to local space
            const Matrix4 invWorld = m_parentNode->GetFullTransform().Inverse();
            localCameraPos = invWorld * localCameraPos;
        }

        // Check each group using containment volumes (if defined) or AABB fallback
        // If multiple groups contain the camera, prefer the one with the smallest
        // bounding box volume (most specific/inner group)
        int32 bestGroupIndex = -1;
        float smallestVolume = std::numeric_limits<float>::max();

        for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
        {
            const auto* group = m_worldModel->GetGroup(i);
            if (group && group->ContainsPoint(localCameraPos))
            {
                const AABB& bbox = group->GetBoundingBox();
                Vector3 size = bbox.max - bbox.min;
                float volume = size.x * size.y * size.z;
                
                if (volume < smallestVolume)
                {
                    smallestVolume = volume;
                    bestGroupIndex = static_cast<int32>(i);
                }
            }
        }

        return bestGroupIndex;
    }

    bool WorldModelInstance::IsPointInside(const Vector3& point) const
    {
        if (!m_worldModel)
        {
            return false;
        }

        // Transform to local space
        Vector3 localPoint = point;
        
        if (m_parentNode)
        {
            const Matrix4 invWorld = m_parentNode->GetFullTransform().Inverse();
            localPoint = invWorld * point;
        }

        // Check against world model bounding box first
        if (!m_worldModel->GetBoundingBox().Intersects(localPoint))
        {
            return false;
        }

        // Check each group using containment volumes (if defined) or AABB fallback
        for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
        {
            const auto* group = m_worldModel->GetGroup(i);
            if (group && group->ContainsPoint(localPoint))
            {
                // For interior groups, we're "inside"
                if (group->IsInterior())
                {
                    return true;
                }
            }
        }

        return false;
    }

    void WorldModelInstance::SetPlacementZone(const uint32 zoneId)
    {
        m_placementZoneId = zoneId;

        for (const ChildInstance& child : m_childInstances)
        {
            child.instance->SetPlacementZone(zoneId);
        }
    }

    void WorldModelInstance::FindZone(const Vector3& point, WorldModelZoneHit& hit) const
    {
        // Hardly any world model has areas, so the transform is only inverted for those
        if (m_worldModel && !m_worldModel->GetAreas().empty())
        {
            Vector3 localPoint = point;
            float sizeScale = 1.0f;
            if (m_parentNode)
            {
                const Vector3& scale = m_parentNode->GetDerivedScale();
                sizeScale = std::abs(scale.x * scale.y * scale.z);
                localPoint = m_parentNode->GetFullTransform().Inverse() * point;
            }

            FindWorldModelZone(*m_worldModel, localPoint, m_placementZoneId, sizeScale, hit);
        }

        for (const ChildInstance& child : m_childInstances)
        {
            child.instance->FindZone(point, hit);
        }
    }

    uint32 WorldModelInstance::GetAmbientColorAtCamera(const Camera& camera) const
    {
        const int32 groupIndex = DetermineCurrentGroup(camera);
        
        if (groupIndex >= 0 && m_worldModel)
        {
            const auto* group = m_worldModel->GetGroup(groupIndex);
            if (group)
            {
                return group->GetAmbientColor();
            }
        }

        // Return world model default ambient
        return m_worldModel ? m_worldModel->GetAmbientColor() : 0xFFFFFFFF;
    }

    void WorldModelInstance::Destroy(Scene& scene)
    {
        // Unregister from scene first, before clearing geometry resets m_geometryCreated
        // which would prevent unregistration in NotifyAttachmentChanged and the destructor
        scene.UnregisterWorldModelInstance(this);

        // Clear all created scene objects
        ClearChildInstances(&scene);
        ClearGeometry(&scene);
        ClearDoodads(&scene);
        ClearKitContent(&scene);
        ClearLights(&scene);
        ClearParticleSystems(&scene);
    }

    const String& WorldModelInstance::GetMovableType() const
    {
        return s_movableType;
    }

    const AABB& WorldModelInstance::GetBoundingBox() const
    {
        return m_worldBoundingBox;
    }

    float WorldModelInstance::GetBoundingRadius() const
    {
        return m_boundingRadius;
    }

    void WorldModelInstance::VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables)
    {
        // Visit each visible group's renderables
        for (const auto& groupRenderable : m_groupRenderables)
        {
            for (const auto& meshViz : groupRenderable.meshVisualizations)
            {
                if (meshViz.entity)
                {
                    meshViz.entity->VisitRenderables(visitor, debugRenderables);
                }
            }
        }

        for (const auto& viz : m_clusterRenderables)
        {
            if (viz.entity)
            {
                viz.entity->VisitRenderables(visitor, debugRenderables);
            }
        }

        for (const auto& entry : m_batches)
        {
            if (entry.batch)
            {
                entry.batch->VisitRenderables(visitor, debugRenderables);
            }
        }

        for (const auto& entry : m_doodadBatches)
        {
            if (entry.batch)
            {
                entry.batch->VisitRenderables(visitor, debugRenderables);
            }
        }

        for (const auto& entry : m_kitBatches)
        {
            if (entry.batch)
            {
                entry.batch->VisitRenderables(visitor, debugRenderables);
            }
        }
    }

    void WorldModelInstance::PopulateRenderQueue(RenderQueue& renderQueue)
    {
        if (!m_worldModel || !IsVisible())
        {
            return;
        }

        // Entity visibility is now set by UpdatePortalCulling, which is called
        // by the Scene before FindVisibleObjects. We don't need to do anything here
        // as the entities render themselves through the normal octree traversal.
    }

    const WorldModelCullBounds& WorldModelInstance::GetCullBounds(const Matrix4& modelToWorld) const
    {
        // Merged geometry does not follow changes to the model either. Without merging, an editor may be changing it
        if (!m_cullBoundsValid || !m_mergingEnabled || !(modelToWorld == m_cullBoundsTransform))
        {
            m_cullBounds = GetWorldModelCullBounds(*m_worldModel, modelToWorld);
            m_cullBoundsTransform = modelToWorld;
            m_cullBoundsValid = true;
        }

        return m_cullBounds;
    }

    bool WorldModelInstance::DetectInteriorView(const PortalFrustum& cameraFrustum, PortalInteriorView& outView) const
    {
        outView.eyeInInterior = false;
        outView.exteriorFrustums.clear();
        outView.enclosed = false;
        outView.rooms.clear();
        if (!m_worldModel || !IsVisible())
        {
            return false;
        }

        // Asked of every world model around in every frame, and hardly ever is the camera inside one
        const Matrix4 modelToWorld = m_parentNode ? m_parentNode->GetFullTransform() : Matrix4::Identity;
        const AABB& rooms = GetCullBounds(modelToWorld).rooms;
        if (rooms.IsNull() || !rooms.Intersects(cameraFrustum.origin) || !IsInWorldModelRoom(*m_worldModel, modelToWorld, cameraFrustum.origin))
        {
            return false;
        }

        std::vector<int32> groups;
        CollectVisiblePortalGroups(*m_worldModel, modelToWorld, cameraFrustum, groups, &outView);
        return outView.eyeInInterior;
    }

    void WorldModelInstance::UpdatePortalCulling(Camera& camera, const PortalFrustum& cameraFrustum, const PortalInteriorView* outsideView)
    {
        if (!m_worldModel)
        {
            return;
        }

        // Ahead of the visibility check on purpose. This is what populates the collision proxies with
        // their world transforms, and collision has to keep working while the world model is hidden -
        // scene collision queries filter on query flags, not on visibility.
        RefreshBatchTransforms();

        if (!IsVisible())
        {
            return;
        }

        // Check if scene's culling is frozen - if so, use cached visibility
        Scene* scene = GetScene();
        const bool cullingFrozen = scene && scene->IsRenderingFrozen();

        if (!cullingFrozen)
        {
            const Matrix4 modelToWorld = m_parentNode ? m_parentNode->GetFullTransform() : Matrix4::Identity;

            // A town has far more houses behind the camera or behind other houses than in front of it
            const bool isHidden = m_partsOcclusionVolume && m_partsOcclusionVolume->IsHidden();
            const bool outOfView = !outsideView && (isHidden || !IsWorldModelInView(GetCullBounds(modelToWorld), cameraFrustum));
            if (outOfView && m_culledOutOfView)
            {
                return;
            }
            m_culledOutOfView = outOfView;

            // Update portal culling visibility
            m_visibleGroups.clear();

            if (outsideView)
            {
                // The camera is inside another world model's room: only what its doors show counts
                m_currentGroup = -1;
                for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
                {
                    const WorldModelGroup* group = m_worldModel->GetGroup(i);
                    if (!group)
                    {
                        continue;
                    }

                    AABB bounds = group->GetBoundingBox();
                    bounds.Transform(modelToWorld);
                    for (const auto& frustum : outsideView->exteriorFrustums)
                    {
                        if (frustum.IsVisible(bounds))
                        {
                            m_visibleGroups.push_back(static_cast<int32>(i));
                            break;
                        }
                    }
                }
            }
            else
            {
                m_currentGroup = DetermineCurrentGroup(camera);
                PortalInteriorView ownView;
                CollectVisiblePortalGroups(*m_worldModel, modelToWorld, cameraFrustum, m_visibleGroups,
                    m_clusterRenderables.empty() ? nullptr : &ownView);

                // Standing in one of this model's own rooms hides the outdoor clusters like any other outdoors
                UpdateClusterVisibility(ownView.eyeInInterior ? &ownView : nullptr);
            }

            if (outsideView)
            {
                UpdateClusterVisibility(outsideView);
            }
        }

        // Update entity visibility based on portal culling.
        // This is called BEFORE the octree traverses scene nodes, so the visibility
        // will be set correctly when entities are processed.
        for (size_t i = 0; i < m_groupRenderables.size(); ++i)
        {
            const bool isVisible = IsGroupVisible(static_cast<int32>(i));

            auto& groupRenderable = m_groupRenderables[i];
            for (auto& meshViz : groupRenderable.meshVisualizations)
            {
                if (meshViz.entity)
                {
                    meshViz.entity->SetVisible(isVisible);
                }
            }
        }

        for (auto& entry : m_batches)
        {
            if (entry.batch)
            {
                // Same NoGroup guard as the doodad batches below. Mesh references always carry a real
                // group index today, but without this a NoGroup batch would cast to -1 and become
                // permanently invisible rather than permanently visible.
                entry.batch->SetVisible(entry.groupIndex == WorldModelNoGroup ||
                    IsGroupVisible(static_cast<int32>(entry.groupIndex)));
            }
        }

        // Doodads are culled by the room they were derived into. Until now they were never culled at
        // all - this loop only walked m_groupRenderables - so every doodad in a dungeon was submitted
        // whenever its bounding box was in frustum, including doodads in sealed-off rooms. Doodads
        // that lie in no room stay visible.
        for (auto& doodad : m_doodadInstances)
        {
            if (doodad.entity)
            {
                doodad.entity->SetVisible(doodad.groupIndex < 0 || IsGroupVisible(doodad.groupIndex));
            }
        }

        for (auto& entry : m_doodadBatches)
        {
            if (entry.batch)
            {
                entry.batch->SetVisible(entry.groupIndex == WorldModelNoGroup ||
                    IsGroupVisible(static_cast<int32>(entry.groupIndex)));
            }
        }

        // Kit props follow the doodad rules: culled by their derived room, always visible outside one.
        for (auto& prop : m_kitInstances)
        {
            if (prop.entity)
            {
                prop.entity->SetVisible(prop.groupIndex < 0 || IsGroupVisible(prop.groupIndex));
            }
        }

        for (auto& entry : m_kitBatches)
        {
            if (entry.batch)
            {
                entry.batch->SetVisible(entry.groupIndex == WorldModelNoGroup ||
                    IsGroupVisible(static_cast<int32>(entry.groupIndex)));
            }
        }

        // Collision proxies are deliberately NOT touched here. Collision must work regardless of what
        // the camera can see: the player stands on the floor of a room that portal culling has just
        // hidden, and camera collision queries run against geometry behind the camera.
    }

    void WorldModelInstance::NotifyAttachmentChanged(Node* parent, bool isTagPoint)
    {
        // Unregister from old scene if we had one
        if (m_parentNode && m_geometryCreated)
        {
            auto* oldSceneNode = dynamic_cast<SceneNode*>(m_parentNode);
            if (oldSceneNode)
            {
                oldSceneNode->GetScene().UnregisterWorldModelInstance(this);
            }
        }

        MovableObject::NotifyAttachmentChanged(parent, isTagPoint);

        // Create geometry when attached to a scene node for the first time
        if (parent && !m_geometryCreated && m_worldModel)
        {
            auto* sceneNode = dynamic_cast<SceneNode*>(parent);
            if (sceneNode)
            {
                // Set the scene reference so portal culling can access the active camera
                SetScene(&sceneNode->GetScene());

                // Register with scene for pre-render portal culling updates
                sceneNode->GetScene().RegisterWorldModelInstance(this);

                // Create renderables for each group
                if (m_mergingEnabled)
                {
                    BuildMergedGeometry(sceneNode->GetScene());
                }
                else if (m_batchingEnabled)
                {
                    BuildBatchedGeometry(sceneNode->GetScene());
                }
                else
                {
                    for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
                    {
                        CreateGroupGeometry(i, sceneNode->GetScene());
                    }
                }

                // Create doodads for the default set
                CreateDoodads(sceneNode->GetScene());

                // Create lights
                CreateLights(sceneNode->GetScene());

                // Dress the shell with its prop kits, after the doodads and before the children
                CreateKitContent(sceneNode->GetScene());

                // Particle systems referenced like meshes (.hpar), once doodads and kits are known
                CreateParticleSystems(sceneNode->GetScene());

                // Instantiate nested world models last, so they hang off a fully built parent
                CreateChildInstances(sceneNode->GetScene());

                m_geometryCreated = true;
            }
        }
        else if (parent && m_geometryCreated)
        {
            // Re-register with the new scene
            auto* sceneNode = dynamic_cast<SceneNode*>(parent);
            if (sceneNode)
            {
                SetScene(&sceneNode->GetScene());
                sceneNode->GetScene().RegisterWorldModelInstance(this);
            }
        }
    }

    void WorldModelInstance::CreateGroupGeometry(size_t groupIndex, Scene& scene)
    {
        if (!m_worldModel)
        {
            return;
        }

        const auto* group = m_worldModel->GetGroup(groupIndex);
        if (!group)
        {
            return;
        }

        GroupRenderable renderable;
        renderable.groupIndex = groupIndex;
        m_groupRenderables.push_back(std::move(renderable));

        // Load and create entities for each mesh reference in this group
        const auto& meshRefs = group->GetMeshRefs();
        for (size_t i = 0; i < meshRefs.size(); ++i)
        {
            if (!meshRefs[i].visible)
            {
                continue;
            }

            CreateMeshRefEntity(groupIndex, i, scene);
        }
    }

    void WorldModelInstance::CreateMeshRefEntity(const size_t groupIndex, const size_t refIndex, Scene& scene)
    {
        PROFILE_SCOPE("WMO: CreateMeshRefEntity");
        const auto* group = m_worldModel ? m_worldModel->GetGroup(groupIndex) : nullptr;
        if (!group || groupIndex >= m_groupRenderables.size())
        {
            return;
        }

        const auto* meshRef = group->GetMeshRef(refIndex);
        if (!meshRef || IsParticleSystemPath(meshRef->meshPath))
        {
            return;
        }

        MeshVisualization viz;

        // Load the mesh
        viz.mesh = MeshManager::Get().Load(meshRef->meshPath);
        if (!viz.mesh)
        {
            return;
        }

        // Create a unique name for the entity
        const String nodeName = m_name + "_group" + std::to_string(groupIndex) + "_mesh" + std::to_string(refIndex);

        // Create scene node under the parent
        viz.node = &scene.CreateSceneNode(nodeName);
        viz.node->SetPosition(meshRef->position);
        viz.node->SetOrientation(meshRef->rotation);
        viz.node->SetScale(meshRef->scale);

        // Attach to parent node - this is needed for proper world transforms,
        // collision detection, and bounding box calculations
        if (m_parentNode)
        {
            static_cast<SceneNode*>(m_parentNode)->AddChild(*viz.node);
        }
        else
        {
            scene.GetRootSceneNode().AddChild(*viz.node);
        }

        // Create entity
        viz.entity = scene.CreateEntity(nodeName + "_entity", viz.mesh);
        if (viz.entity)
        {
            viz.entity->SetQueryFlags(GetQueryFlags());
            viz.entity->SetOcclusionVolume(GetPartsOcclusionVolume(scene));
            viz.node->AttachObject(*viz.entity);

            // Apply material override if specified
            if (!meshRef->materialOverride.empty())
            {
                auto material = MaterialManager::Get().Load(meshRef->materialOverride);
                if (material)
                {
                    viz.entity->SetMaterial(material);
                }
            }
        }

        m_groupRenderables[groupIndex].meshVisualizations.push_back(std::move(viz));
    }

    WorldModelMeshLookup WorldModelInstance::MakeMeshLookup()
    {
        return [this](const String& meshPath) -> const WorldModelMeshFacts*
        {
            const auto cached = m_meshFactsCache.find(meshPath);
            if (cached != m_meshFactsCache.end())
            {
                return &cached->second;
            }

            const MeshPtr mesh = MeshManager::Get().Load(meshPath);
            if (!mesh)
            {
                // Reported as unresolvable; the bucketer sends the placement down the entity path,
                // where the existing load failure handling logs it.
                return nullptr;
            }

            WorldModelMeshFacts facts;
            facts.submeshCount = mesh->GetSubMeshCount();
            facts.batchable = CanBatchMesh(*mesh);

            return &m_meshFactsCache.emplace(meshPath, facts).first->second;
        };
    }

    const std::shared_ptr<OcclusionVolume>& WorldModelInstance::GetPartsOcclusionVolume(Scene& scene)
    {
        if (!m_partsOcclusionVolume)
        {
            m_partsOcclusionVolume = scene.GetOcclusionCuller().CreateVolume();
        }

        return m_partsOcclusionVolume;
    }

    void WorldModelInstance::EnsureBatchRootNode(Scene& scene)
    {
        if (m_batchRootNode)
        {
            return;
        }

        // Deliberately a child of the scene root rather than of this instance's placement node.
        // Batches and collision proxies both hold world-space data, and MovableObject::GetWorldBoundingBox
        // transforms local bounds by the parent's full transform - hanging them off the placement
        // node would apply the placement transform a second time.
        m_batchRootNode = &scene.CreateSceneNode(m_name + "_batches");
        scene.GetRootSceneNode().AddChild(*m_batchRootNode);
    }

    void WorldModelInstance::WarnMissingInstancedVariant(const String& materialName)
    {
        if (!m_warnedInstancingMaterials.insert(materialName).second)
        {
            return;
        }

        WLOG("World model '" << m_name << "': material '" << materialName << "' has no compiled instanced "
            "vertex shader variant - its geometry falls back to one draw call per placement. "
            "Recompile/resave the material to enable batching.");
    }

    bool WorldModelInstance::CreateBatch(Scene& scene, const WorldModelBucket& bucket, std::vector<BatchEntry>& target)
    {
        const MeshPtr mesh = MeshManager::Get().Load(bucket.key.meshPath);
        MaterialPtr material;

        if (mesh && mesh->GetSubMeshCount() > bucket.key.submeshIndex)
        {
            if (!bucket.key.materialOverride.empty())
            {
                material = MaterialManager::Get().Load(bucket.key.materialOverride);
            }
            if (!material)
            {
                material = mesh->GetSubMesh(bucket.key.submeshIndex).GetMaterial();
            }
        }

        if (!mesh || !material)
        {
            // Reported, never silent: the caller drops this bucket from the collision pass too.
            // Bailing out quietly would leave the bucket with a collision proxy but no geometry -
            // invisible yet solid, which is the worst outcome this feature can produce.
            ELOG("World model '" << m_name << "': cannot batch '" << bucket.key.meshPath << "' submesh "
                << bucket.key.submeshIndex << " (" << (mesh ? "no material" : "mesh failed to load")
                << ") - falling back to one renderable per placement");
            return false;
        }

        const String batchName = m_name + "_batch" + std::to_string(m_batchNameCounter++) +
            "_g" + std::to_string(static_cast<int64>(bucket.key.groupIndex)) +
            "_s" + std::to_string(bucket.key.submeshIndex);

        BatchEntry entry;
        entry.batch = std::make_shared<WorldModelBatch>(batchName, mesh, bucket.key.submeshIndex, material);
        entry.groupIndex = bucket.key.groupIndex;
        entry.submeshIndex = bucket.key.submeshIndex;
        entry.placements = bucket.placements;

        // Upload before attaching, so the node's bounds are computed from real instance bounds the
        // first time round rather than from an empty batch. RefreshBatchTransforms re-uploads later
        // if the placement transform ever changes.
        Vector3 parentPosition;
        Quaternion parentOrientation;
        Vector3 parentScale;
        GetPlacementTransform(parentPosition, parentOrientation, parentScale);

        for (const auto& placement : entry.placements)
        {
            MeshInstanceData instance;
            instance.worldMatrix = ComposeWorldTransform(parentPosition, parentOrientation, parentScale, placement);
            entry.batch->AddInstance(instance);
        }
        entry.batch->UploadInstances(GraphicsDevice::Get());

        entry.node = m_batchRootNode->CreateChildSceneNode();
        entry.batch->SetOcclusionVolume(GetPartsOcclusionVolume(scene));
        entry.node->AttachObject(*entry.batch);
        entry.batch->SetScene(&scene);

        // Batches carry no collision geometry and must never be picked; the proxies do that job.
        entry.batch->SetQueryFlags(0);

        target.push_back(std::move(entry));
        return true;
    }

    void WorldModelInstance::BuildCollisionProxies(Scene& scene, const std::vector<WorldModelBucket>& buckets, std::vector<CollisionEntry>& target)
    {
        PROFILE_SCOPE("WMO: BuildCollisionProxies");
        // One proxy per (mesh, material override) across the whole world model, not per room and not
        // per submesh: a proxy walks the mesh's collision tree once for all its instances, so a proxy
        // per submesh would report the same hit once per submesh.
        std::map<std::pair<String, String>, size_t> proxyIndices;

        for (const auto& bucket : buckets)
        {
            // Every submesh of a mesh produces its own bucket holding the same placements, so only
            // the first submesh contributes collision.
            if (bucket.key.submeshIndex != 0)
            {
                continue;
            }

            const MeshPtr mesh = MeshManager::Get().Load(bucket.key.meshPath);
            if (!mesh || mesh->GetCollisionTree().IsEmpty())
            {
                continue;
            }

            const auto proxyKey = std::make_pair(bucket.key.meshPath, bucket.key.materialOverride);
            auto it = proxyIndices.find(proxyKey);
            if (it == proxyIndices.end())
            {
                CollisionEntry entry;
                entry.mesh = mesh;
                if (!bucket.key.materialOverride.empty())
                {
                    entry.materialOverride = MaterialManager::Get().Load(bucket.key.materialOverride);
                }

                it = proxyIndices.emplace(proxyKey, target.size()).first;
                target.push_back(std::move(entry));
            }

            auto& proxy = target[it->second];
            proxy.placements.insert(proxy.placements.end(), bucket.placements.begin(), bucket.placements.end());
        }

        for (size_t i = 0; i < target.size(); ++i)
        {
            auto& entry = target[i];
            if (entry.collision)
            {
                continue;
            }

            entry.collision = std::make_shared<InstancedMeshCollision>(
                m_name + "_collision" + std::to_string(m_collisionProxyCounter++), entry.mesh);
            entry.collision->SetMaterialOverride(entry.materialOverride);

            // Matches what CreateMeshRefEntity gives its entities, so movement, the camera and
            // picking keep finding this geometry exactly as before.
            entry.collision->SetQueryFlags(GetQueryFlags());

            entry.node = m_batchRootNode->CreateChildSceneNode();
            entry.node->AttachObject(*entry.collision);
            entry.collision->SetScene(&scene);
        }
    }

    void WorldModelInstance::RefreshCollisionProxies(
        std::vector<CollisionEntry>& entries,
        const Vector3& parentPosition,
        const Quaternion& parentOrientation,
        const Vector3& parentScale)
    {
        for (auto& entry : entries)
        {
            if (!entry.node || !entry.collision)
            {
                continue;
            }

            entry.collision->ClearInstances();
            for (const auto& placement : entry.placements)
            {
                entry.collision->AddInstance(
                    ComposeWorldTransform(parentPosition, parentOrientation, parentScale, placement));
            }
            entry.collision->Finalize();

            // The proxy is attached with no instances (and therefore null bounds), and
            // OctreeNode::UpdateBounds only inserts a node into the octree once its world AABB is
            // non-null. Without this the proxy would not enter the octree until some later node
            // update, leaving freshly streamed dungeon geometry non-collidable for a frame or two -
            // long enough to fall through a floor.
            entry.node->UpdateBounds();
        }
    }

    void WorldModelInstance::RefreshBatchTransforms()
    {
        if (m_batches.empty() && m_doodadBatches.empty() && m_kitBatches.empty() &&
            m_collisionProxies.empty() && m_doodadCollisionProxies.empty() && m_kitCollisionProxies.empty())
        {
            return;
        }

        const Matrix4 parentTransform = m_parentNode ? m_parentNode->GetFullTransform() : Matrix4::Identity;
        if (!m_batchesDirty && parentTransform == m_lastBatchTransform)
        {
            return;
        }

        Vector3 parentPosition;
        Quaternion parentOrientation;
        Vector3 parentScale;
        GetPlacementTransform(parentPosition, parentOrientation, parentScale);

        auto& device = GraphicsDevice::Get();

        const auto rebuild = [&](std::vector<BatchEntry>& entries)
        {
            for (auto& entry : entries)
            {
                if (!entry.batch)
                {
                    continue;
                }

                entry.batch->ClearInstances();
                for (const auto& placement : entry.placements)
                {
                    MeshInstanceData instance;
                    instance.worldMatrix = ComposeWorldTransform(parentPosition, parentOrientation, parentScale, placement);
                    entry.batch->AddInstance(instance);
                }

                entry.batch->UploadInstances(device);

                // The batch's bounds just changed, so the node that carries it has to recompute its
                // own world bounds and re-place itself in the octree.
                if (entry.node)
                {
                    entry.node->UpdateBounds();
                }
            }
        };

        rebuild(m_batches);
        rebuild(m_doodadBatches);
        rebuild(m_kitBatches);

        RefreshCollisionProxies(m_collisionProxies, parentPosition, parentOrientation, parentScale);
        RefreshCollisionProxies(m_doodadCollisionProxies, parentPosition, parentOrientation, parentScale);
        RefreshCollisionProxies(m_kitCollisionProxies, parentPosition, parentOrientation, parentScale);

        m_lastBatchTransform = parentTransform;
        m_batchesDirty = false;
    }

    void WorldModelInstance::GetPlacementTransform(Vector3& outPosition, Quaternion& outOrientation, Vector3& outScale) const
    {
        if (m_parentNode)
        {
            outPosition = m_parentNode->GetDerivedPosition();
            outOrientation = m_parentNode->GetDerivedOrientation();
            outScale = m_parentNode->GetDerivedScale();
            return;
        }

        outPosition = Vector3::Zero;
        outOrientation = Quaternion::Identity;
        outScale = Vector3::UnitScale;
    }

    void WorldModelInstance::DestroyBatches(std::vector<BatchEntry>& entries, Scene* scene)
    {
        for (auto& entry : entries)
        {
            if (entry.batch && entry.node)
            {
                entry.node->DetachObject(*entry.batch);
            }

            if (scene && entry.node)
            {
                scene->DestroySceneNode(*entry.node);
            }

            entry.batch.reset();
            entry.node = nullptr;
        }
        entries.clear();
    }

    void WorldModelInstance::DestroyCollisionProxies(std::vector<CollisionEntry>& entries, Scene* scene)
    {
        for (auto& entry : entries)
        {
            if (entry.collision && entry.node)
            {
                entry.node->DetachObject(*entry.collision);
            }

            if (scene && entry.node)
            {
                scene->DestroySceneNode(*entry.node);
            }

            entry.collision.reset();
            entry.node = nullptr;
        }
        entries.clear();
    }

    void WorldModelInstance::ClearBatches(Scene* scene)
    {
        DestroyBatches(m_batches, scene);
        DestroyBatches(m_doodadBatches, scene);
        DestroyBatches(m_kitBatches, scene);
        DestroyCollisionProxies(m_collisionProxies, scene);
        DestroyCollisionProxies(m_doodadCollisionProxies, scene);
        DestroyCollisionProxies(m_kitCollisionProxies, scene);

        if (m_batchRootNode && scene)
        {
            scene->DestroySceneNode(*m_batchRootNode);
        }
        m_batchRootNode = nullptr;

        m_meshFactsCache.clear();
        m_batchesDirty = true;
    }

    void WorldModelInstance::NotifyMoved()
    {
        MovableObject::NotifyMoved();

        // Instance matrices are world-space, so a change to the placement transform invalidates them.
        m_batchesDirty = true;
    }

    bool WorldModelInstance::CanBatchMesh(const Mesh& mesh)
    {
        // Skinned geometry: GraphicsDevice picks the instanced vertex shader unconditionally once an
        // instance buffer is bound, so bone indices and bone matrices would simply be ignored and the
        // mesh would render in its bind pose at best.
        if (mesh.HasSkeleton())
        {
            return false;
        }

        if (mesh.GetSubMeshCount() == 0)
        {
            return false;
        }

        for (uint16 i = 0; i < mesh.GetSubMeshCount(); ++i)
        {
            // Not const: SubMesh::GetMaterial has no const overload.
            SubMesh& subMesh = mesh.GetSubMesh(i);

            // The instanced draw path only issues DrawIndexedInstanced; a submesh without index data
            // would silently render nothing.
            if (!subMesh.indexData || subMesh.indexData->indexCount == 0)
            {
                return false;
            }

            const VertexData* vertexData = subMesh.useSharedVertices ? mesh.sharedVertexData.get() : subMesh.vertexData.get();
            if (!vertexData || !vertexData->vertexDeclaration)
            {
                return false;
            }

            // HasSkeleton only checks that a skeleton name is set, so a mesh carrying blend data
            // without a resolvable skeleton would otherwise slip through the check above.
            if (vertexData->vertexDeclaration->FindElementBySemantic(VertexElementSemantic::BlendIndices))
            {
                return false;
            }

            if (!MaterialSupportsInstancing(subMesh.GetMaterial()))
            {
                return false;
            }
        }

        return true;
    }

    bool WorldModelInstance::MaterialSupportsInstancing(const MaterialPtr& material)
    {
        if (!material)
        {
            return false;
        }

        // Update() is what turns compiled bytecode into shader objects. It is guarded by dirty flags
        // internally, so calling it here is cheap and idempotent - and it has to happen now, because
        // waiting until Apply() would be far too late to pick a rendering path.
        material->Update();
        return material->GetVertexShader(VertexShaderType::Instanced) != nullptr;
    }

    int32 WorldModelInstance::FindGroupContaining(const Vector3& localPoint) const
    {
        if (!m_worldModel)
        {
            return -1;
        }

        // Only trust the assignment when the author actually defined the rooms' shapes. Without
        // containment volumes, WorldModelGroup::ContainsPoint falls back to the group's AABB, and a
        // modular dungeon's room AABBs overlap freely - so a prop's pivot can easily land inside a
        // neighbouring room's box and the smallest-volume tiebreak would then hide it whenever the
        // player is in the room it visually belongs to. Doodads were never culled at all before this,
        // so a wrong assignment is a pure regression; returning "no room" keeps them always visible.
        bool anyContainmentVolumes = false;
        for (size_t i = 0; i < m_worldModel->GetGroupCount() && !anyContainmentVolumes; ++i)
        {
            const auto* group = m_worldModel->GetGroup(i);
            anyContainmentVolumes = group && !group->GetContainmentVolumes().empty();
        }

        if (!anyContainmentVolumes)
        {
            return -1;
        }

        // If several groups contain the point, prefer the one with the smallest bounding box, i.e.
        // the most specific room. Same rule DetermineCurrentGroup applies to the camera.
        int32 bestGroupIndex = -1;
        float smallestVolume = std::numeric_limits<float>::max();

        for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
        {
            const auto* group = m_worldModel->GetGroup(i);
            if (!group || !group->ContainsPoint(localPoint))
            {
                continue;
            }

            const AABB& bbox = group->GetBoundingBox();
            const Vector3 size = bbox.max - bbox.min;
            const float volume = size.x * size.y * size.z;

            if (volume < smallestVolume)
            {
                smallestVolume = volume;
                bestGroupIndex = static_cast<int32>(i);
            }
        }

        return bestGroupIndex;
    }

    bool WorldModelInstance::IsGroupVisible(const int32 groupIndex) const
    {
        return std::find(m_visibleGroups.begin(), m_visibleGroups.end(), groupIndex) != m_visibleGroups.end();
    }

    void WorldModelInstance::BuildBatchedGeometry(Scene& scene)
    {
        PROFILE_SCOPE("WMO: BuildBatchedGeometry");
        if (!m_worldModel)
        {
            return;
        }

        // One (initially empty) group renderable per group, so that group index stays usable as an
        // index into m_groupRenderables. Demoted placements land in these.
        for (size_t i = 0; i < m_worldModel->GetGroupCount(); ++i)
        {
            GroupRenderable renderable;
            renderable.groupIndex = i;
            m_groupRenderables.push_back(std::move(renderable));
        }

        // Collect every visible mesh reference as a placement.
        std::vector<WorldModelPlacementInput> placements;
        std::vector<WorldModelPlacementInput> ineligible;

        for (size_t groupIndex = 0; groupIndex < m_worldModel->GetGroupCount(); ++groupIndex)
        {
            const auto* group = m_worldModel->GetGroup(groupIndex);
            if (!group)
            {
                continue;
            }

            const auto& meshRefs = group->GetMeshRefs();
            for (size_t refIndex = 0; refIndex < meshRefs.size(); ++refIndex)
            {
                const auto& meshRef = meshRefs[refIndex];
                if (!meshRef.visible || IsParticleSystemPath(meshRef.meshPath))
                {
                    continue;
                }

                WorldModelPlacementInput placement;
                placement.groupIndex = groupIndex;
                placement.sourceIndex = refIndex;
                placement.meshPath = meshRef.meshPath;
                placement.materialOverride = meshRef.materialOverride;
                placement.position = meshRef.position;
                placement.rotation = meshRef.rotation;
                placement.scale = meshRef.scale;

                // An override replaces the material of every submesh, so it alone decides whether
                // this placement can be instanced. Checked here rather than in the bucketer, which
                // only knows mesh paths.
                if (!meshRef.materialOverride.empty() &&
                    !MaterialSupportsInstancing(MaterialManager::Get().Load(meshRef.materialOverride)))
                {
                    WarnMissingInstancedVariant(meshRef.materialOverride);
                    ineligible.push_back(std::move(placement));
                    continue;
                }

                placements.push_back(std::move(placement));
            }
        }

        std::vector<WorldModelBucket> buckets;
        std::vector<WorldModelPlacementInput> singletons;
        BuildWorldModelBuckets(placements, MakeMeshLookup(), kMinInstancesPerBatch, buckets, singletons);

        EnsureBatchRootNode(scene);

        std::vector<WorldModelBucket> realizedBuckets;
        realizedBuckets.reserve(buckets.size());

        for (const auto& bucket : buckets)
        {
            if (CreateBatch(scene, bucket, m_batches))
            {
                realizedBuckets.push_back(bucket);
            }
            else if (bucket.key.submeshIndex == 0)
            {
                // Only submesh 0 falls back, because the entity path draws every submesh of a mesh
                // together - one entity per placement, not one per submesh.
                for (const auto& placement : bucket.placements)
                {
                    CreateMeshRefEntity(placement.groupIndex, placement.sourceIndex, scene);
                }
            }
        }

        // Everything batching could not take renders exactly as it did before.
        for (const auto& placement : singletons)
        {
            CreateMeshRefEntity(placement.groupIndex, placement.sourceIndex, scene);
        }
        for (const auto& placement : ineligible)
        {
            CreateMeshRefEntity(placement.groupIndex, placement.sourceIndex, scene);
        }

        // Collision for actually-batched placements only: demoted ones still have their entity, which
        // carries its own collision, and adding a proxy for them too would report every hit twice.
        BuildCollisionProxies(scene, realizedBuckets, m_collisionProxies);

        m_batchesDirty = true;
    }

    void WorldModelInstance::CreateDoodads(Scene& scene)
    {
        PROFILE_SCOPE("WMO: CreateDoodads");
        if (!m_worldModel)
        {
            return;
        }

        const auto& doodads = m_worldModel->GetDoodads();
        const auto& doodadNames = m_worldModel->GetDoodadNames();

        // Gather the doodads of the active sets, deriving the room each one sits in.
        //
        // The room has to be derived by point-in-group testing: WorldModelGroup::GetDoodadRefs()
        // looks like it exists for exactly this, but nothing in the serializer or the editor ever
        // populates it, so it is always empty.
        std::vector<WorldModelPlacementInput> placements;

        for (const uint32 doodadIndex : GetActiveDoodadIndices())
        {
            const auto& doodad = doodads[doodadIndex];
            if (IsParticleSystemPath(doodadNames[doodad.nameIndex]))
            {
                continue;
            }

            const int32 groupIndex = FindGroupContaining(doodad.position);

            WorldModelPlacementInput placement;
            placement.groupIndex = groupIndex < 0 ? WorldModelNoGroup : static_cast<size_t>(groupIndex);
            placement.sourceIndex = doodadIndex;
            placement.meshPath = doodadNames[doodad.nameIndex];
            placement.position = doodad.position;
            placement.rotation = doodad.rotation;
            placement.scale = Vector3(doodad.scale, doodad.scale, doodad.scale);

            placements.push_back(std::move(placement));
        }

        RealizePlacements(scene, placements, m_doodadInstances, m_doodadBatches, m_doodadCollisionProxies);
    }

    std::vector<uint32> WorldModelInstance::GetActiveDoodadIndices() const
    {
        std::vector<uint32> indices;
        if (!m_worldModel)
        {
            return indices;
        }

        const auto& doodadSets = m_worldModel->GetDoodadSets();
        const auto& doodads = m_worldModel->GetDoodads();
        const auto& doodadNames = m_worldModel->GetDoodadNames();

        // Always include set 0 (global set) plus the active set
        std::vector<std::pair<uint32, uint32>> setsToLoad;

        // Add global set if it exists
        if (!doodadSets.empty())
        {
            setsToLoad.push_back({doodadSets[0].startIndex, doodadSets[0].count});
        }

        // Add active set if different from global and valid
        if (m_activeDoodadSet > 0 && m_activeDoodadSet < doodadSets.size())
        {
            const auto& activeSet = doodadSets[m_activeDoodadSet];
            setsToLoad.push_back({activeSet.startIndex, activeSet.count});
        }

        for (const auto& [startIndex, count] : setsToLoad)
        {
            for (uint32 i = 0; i < count; ++i)
            {
                const uint32 doodadIndex = startIndex + i;
                if (doodadIndex < doodads.size() && doodads[doodadIndex].nameIndex < doodadNames.size())
                {
                    indices.push_back(doodadIndex);
                }
            }
        }

        return indices;
    }

    void WorldModelInstance::CollectSoundEmitters(std::vector<PlacedSoundEmitter>& out) const
    {
        if (!m_worldModel)
        {
            return;
        }

        Vector3 placementPosition;
        Quaternion placementOrientation;
        Vector3 placementScale;
        GetPlacementTransform(placementPosition, placementOrientation, placementScale);

        // A mesh placed in model space, inside a placement in world space. Composed point by point
        // rather than as one transform, which a non-uniform placement scale would distort.
        const auto addMesh = [&](const String& meshPath, const Vector3& position, const Quaternion& rotation, const Vector3& scale)
        {
            if (meshPath.empty() || IsParticleSystemPath(meshPath))
            {
                return;
            }

            // Cached: every mesh of the instance was loaded when its geometry was created
            const MeshPtr mesh = MeshManager::Get().Load(meshPath);
            if (!mesh || mesh->GetSoundEmitters().empty())
            {
                return;
            }

            std::vector<PlacedSoundEmitter> local;
            AppendPlacedSoundEmitters(*mesh, position, rotation, scale, local);
            for (PlacedSoundEmitter& emitter : local)
            {
                const Vector3 scaled(emitter.position.x * placementScale.x, emitter.position.y * placementScale.y, emitter.position.z * placementScale.z);
                emitter.position = placementPosition + placementOrientation * scaled;
                out.push_back(emitter);
            }
        };

        for (size_t groupIndex = 0; groupIndex < m_worldModel->GetGroupCount(); ++groupIndex)
        {
            if (const auto* group = m_worldModel->GetGroup(groupIndex))
            {
                for (const WorldModelMeshRef& meshRef : group->GetMeshRefs())
                {
                    if (meshRef.visible)
                    {
                        addMesh(meshRef.meshPath, meshRef.position, meshRef.rotation, meshRef.scale);
                    }
                }
            }
        }

        const auto& doodads = m_worldModel->GetDoodads();
        const auto& doodadNames = m_worldModel->GetDoodadNames();
        for (const uint32 doodadIndex : GetActiveDoodadIndices())
        {
            const auto& doodad = doodads[doodadIndex];
            addMesh(doodadNames[doodad.nameIndex], doodad.position, doodad.rotation, Vector3(doodad.scale, doodad.scale, doodad.scale));
        }

        for (const auto& kit : m_kits)
        {
            if (!kit)
            {
                continue;
            }

            for (const WorldModelMeshRef& prop : kit->props)
            {
                if (prop.visible)
                {
                    addMesh(prop.meshPath, prop.position, prop.rotation, prop.scale);
                }
            }
        }

        for (const ChildInstance& child : m_childInstances)
        {
            if (child.instance)
            {
                child.instance->CollectSoundEmitters(out);
            }
        }
    }

    void WorldModelInstance::RealizePlacements(Scene& scene, const std::vector<WorldModelPlacementInput>& placements,
        std::vector<DoodadInstance>& instances, std::vector<BatchEntry>& batches, std::vector<CollisionEntry>& proxies)
    {
        std::vector<WorldModelPlacementInput> unbatched;

        if (m_batchingEnabled)
        {
            // An override replaces the material of every submesh, so it alone decides whether a
            // placement can be instanced. Checked here rather than in the bucketer, which only knows
            // mesh paths. Same rule BuildBatchedGeometry applies to the mesh references.
            std::vector<WorldModelPlacementInput> eligible;
            eligible.reserve(placements.size());
            for (const auto& placement : placements)
            {
                if (!placement.materialOverride.empty() &&
                    !MaterialSupportsInstancing(MaterialManager::Get().Load(placement.materialOverride)))
                {
                    WarnMissingInstancedVariant(placement.materialOverride);
                    unbatched.push_back(placement);
                    continue;
                }

                eligible.push_back(placement);
            }

            std::vector<WorldModelBucket> buckets;
            BuildWorldModelBuckets(eligible, MakeMeshLookup(), kMinInstancesPerBatch, buckets, unbatched);

            EnsureBatchRootNode(scene);

            std::vector<WorldModelBucket> realizedBuckets;
            realizedBuckets.reserve(buckets.size());

            for (const auto& bucket : buckets)
            {
                if (CreateBatch(scene, bucket, batches))
                {
                    realizedBuckets.push_back(bucket);
                }
                else if (bucket.key.submeshIndex == 0)
                {
                    // Fall back to the per-placement entity path rather than leaving this bucket with
                    // a collision proxy and no geometry.
                    unbatched.insert(unbatched.end(), bucket.placements.begin(), bucket.placements.end());
                }
            }

            BuildCollisionProxies(scene, realizedBuckets, proxies);
            m_batchesDirty = true;
        }
        else
        {
            unbatched = placements;
        }

        // Kit props and doodads share this path, so the node names must tell them apart.
        const String namePrefix = m_name + (&instances == &m_kitInstances ? "_kitprop" : "_doodad");

        // Anything not batched keeps the ordinary one-entity-per-placement path. Transform and
        // material override come from the placement itself, never from the list it was built from.
        size_t counter = instances.size();
        for (const auto& placement : unbatched)
        {
            auto mesh = MeshManager::Get().Load(placement.meshPath);
            if (!mesh)
            {
                continue;
            }

            DoodadInstance instance;
            instance.groupIndex = placement.groupIndex == WorldModelNoGroup
                ? -1
                : static_cast<int32>(placement.groupIndex);

            // Create scene node
            const String nodeName = namePrefix + std::to_string(counter++);
            instance.node = &scene.CreateSceneNode(nodeName);
            instance.node->SetPosition(placement.position);
            instance.node->SetOrientation(placement.rotation);
            instance.node->SetScale(placement.scale);

            // Attach to parent node
            if (m_parentNode)
            {
                static_cast<SceneNode*>(m_parentNode)->AddChild(*instance.node);
            }
            else
            {
                scene.GetRootSceneNode().AddChild(*instance.node);
            }

            // Create entity
            instance.entity = scene.CreateEntity(nodeName + "_entity", mesh);
            if (instance.entity)
            {
                instance.entity->SetQueryFlags(GetQueryFlags());
                instance.entity->SetOcclusionVolume(GetPartsOcclusionVolume(scene));
                instance.node->AttachObject(*instance.entity);

                if (!placement.materialOverride.empty())
                {
                    if (const auto material = MaterialManager::Get().Load(placement.materialOverride))
                    {
                        instance.entity->SetMaterial(material);
                    }
                }
            }

            instances.push_back(std::move(instance));
        }
    }

    void WorldModelInstance::CreateKitContent(Scene& scene)
    {
        PROFILE_SCOPE("WMO: CreateKitContent");
        m_kitPropGroups.clear();

        std::vector<WorldModelPlacementInput> placements;
        size_t propIndex = 0;

        for (const auto& kit : m_kits)
        {
            if (!kit)
            {
                continue;
            }

            for (const auto& prop : kit->props)
            {
                if (!prop.visible || prop.meshPath.empty() || IsParticleSystemPath(prop.meshPath))
                {
                    continue;
                }

                // Same room derivation as the doodads: props outside every room are never culled.
                const int32 groupIndex = FindGroupContaining(prop.position);
                m_kitPropGroups.push_back(groupIndex);

                WorldModelPlacementInput placement;
                placement.groupIndex = groupIndex < 0 ? WorldModelNoGroup : static_cast<size_t>(groupIndex);
                placement.sourceIndex = propIndex++;
                placement.meshPath = prop.meshPath;
                placement.materialOverride = prop.materialOverride;
                placement.position = prop.position;
                placement.rotation = prop.rotation;
                placement.scale = prop.scale;

                placements.push_back(std::move(placement));
            }
        }

        if (!placements.empty())
        {
            RealizePlacements(scene, placements, m_kitInstances, m_kitBatches, m_kitCollisionProxies);
        }

        for (const auto& kit : m_kits)
        {
            if (!kit)
            {
                continue;
            }

            for (const auto& light : kit->lights)
            {
                CreateLightFrom(scene, light, m_kitLightInstances);
            }
        }
    }

    void WorldModelInstance::ClearKitContent(Scene* scene)
    {
        DestroyPlacementEntities(m_kitInstances, scene);
        DestroyBatches(m_kitBatches, scene);
        DestroyCollisionProxies(m_kitCollisionProxies, scene);
        DestroyLightInstances(m_kitLightInstances, scene);
        m_kitPropGroups.clear();
    }

    void WorldModelInstance::DestroyPlacementEntities(std::vector<DoodadInstance>& instances, Scene* scene)
    {
        for (auto& instance : instances)
        {
            if (instance.entity && instance.node)
            {
                instance.node->DetachObject(*instance.entity);
            }

            if (scene)
            {
                if (instance.entity)
                {
                    scene->DestroyEntity(*instance.entity);
                }
                if (instance.node)
                {
                    scene->DestroySceneNode(*instance.node);
                }
            }

            instance.entity = nullptr;
            instance.node = nullptr;
        }
        instances.clear();
    }

    void WorldModelInstance::ClearDoodads(Scene* scene)
    {
        DestroyPlacementEntities(m_doodadInstances, scene);

        // Batched doodads and their collision go too - changing the active doodad set rebuilds all
        // of it. The mesh references' batches and collision are deliberately left alone.
        DestroyBatches(m_doodadBatches, scene);
        DestroyCollisionProxies(m_doodadCollisionProxies, scene);
    }

    void WorldModelInstance::CreateLights(Scene& scene)
    {
        PROFILE_SCOPE("WMO: CreateLights");
        ClearLights(&scene);

        if (!m_worldModel)
        {
            return;
        }

        for (const auto& wmoLight : m_worldModel->GetLights())
        {
            CreateLightFrom(scene, wmoLight, m_lightInstances);
        }
    }

    void WorldModelInstance::CreateLightFrom(Scene& scene, const WorldModelLight& wmoLight, std::vector<LightInstance>& target)
    {
        // Skip ambient lights - they don't map to scene lights
        if (wmoLight.type == WorldModelLight::LightType::Ambient)
        {
            return;
        }

        // Map WMO light type to scene light type
        LightType sceneType = LightType::Point;
        switch (wmoLight.type)
        {
        case WorldModelLight::LightType::Omni:
            sceneType = LightType::Point;
            break;
        case WorldModelLight::LightType::Spot:
            sceneType = LightType::Spot;
            break;
        case WorldModelLight::LightType::Direct:
            sceneType = LightType::Directional;
            break;
        default:
            break;
        }

        // Create a unique name for this light. Kit lights get their own prefix so they can never
        // collide with the model's own lights, which are numbered independently.
        const String baseName = m_parentNode ? m_parentNode->GetName() : "wmo";
        const char* prefix = &target == &m_kitLightInstances ? "_kitlight_" : "_light_";
        const String lightName = baseName + prefix + std::to_string(target.size());

        // Create scene node for the light
        SceneNode& lightNode = scene.CreateSceneNode(lightName + "_node");

        // Attach to parent node
        if (m_parentNode)
        {
            static_cast<SceneNode*>(m_parentNode)->AddChild(lightNode);
        }
        else
        {
            scene.GetRootSceneNode().AddChild(lightNode);
        }

        // Set light position relative to parent
        lightNode.SetPosition(wmoLight.position);

        // Only set orientation for spot/directional lights that actually use it
        // Validate quaternion before using to avoid NaN issues
        if (sceneType != LightType::Point)
        {
            Quaternion rotation = wmoLight.rotation;
            const float lengthSq = rotation.x * rotation.x + rotation.y * rotation.y +
                                   rotation.z * rotation.z + rotation.w * rotation.w;
            if (lengthSq > 0.001f)
            {
                rotation.Normalize();
                lightNode.SetOrientation(rotation);
            }
        }

        // Create the light
        Light& light = scene.CreateLight(lightName, sceneType);

        // Convert ARGB color to Vector4 (RGBA, normalized)
        // Format: 0xAARRGGBB
        const float r = static_cast<float>((wmoLight.color >> 16) & 0xFF) / 255.0f;
        const float g = static_cast<float>((wmoLight.color >> 8) & 0xFF) / 255.0f;
        const float b = static_cast<float>((wmoLight.color >> 0) & 0xFF) / 255.0f;
        light.SetColor(Vector4(r, g, b, 1.0f));

        // Set intensity - clamp to reasonable range to avoid over-brightening
        const float clampedIntensity = std::min(wmoLight.intensity, 10.0f);
        light.SetIntensity(clampedIntensity);

        // Set range from attenuation end
        if (wmoLight.useAttenuation && wmoLight.attenuationEnd > 0.0f)
        {
            light.SetRange(wmoLight.attenuationEnd);
        }
        else
        {
            // Default range if no attenuation
            light.SetRange(50.0f);
        }

        if (sceneType == LightType::Spot)
        {
            light.SetOuterConeAngle(wmoLight.outerConeAngle);
            light.SetInnerConeAngle(wmoLight.innerConeAngle);
        }
        light.SetFogScattering(wmoLight.fogScattering);
        light.SetFlicker(wmoLight.flicker);

        // Attach light to node
        lightNode.AttachObject(light);

        // Store the light instance
        LightInstance instance;
        instance.light = &light;
        instance.node = &lightNode;
        target.push_back(std::move(instance));
    }

    void WorldModelInstance::ClearLights(Scene* scene)
    {
        DestroyLightInstances(m_lightInstances, scene);
    }

    void WorldModelInstance::DestroyLightInstances(std::vector<LightInstance>& lights, Scene* scene)
    {
        for (auto& lightInstance : lights)
        {
            if (lightInstance.light && lightInstance.node)
            {
                lightInstance.node->DetachObject(*lightInstance.light);
            }

            if (scene)
            {
                if (lightInstance.light)
                {
                    scene->DestroyLight(*lightInstance.light);
                }
                if (lightInstance.node)
                {
                    scene->DestroySceneNode(*lightInstance.node);
                }
            }

            lightInstance.light = nullptr;
            lightInstance.node = nullptr;
        }
        lights.clear();
    }

    void WorldModelInstance::CreateParticleSystems(Scene& scene)
    {
        PROFILE_SCOPE("WMO: CreateParticleSystems");
        ClearParticleSystems(&scene);

        if (!m_worldModel)
        {
            return;
        }

        const auto add = [&](const String& path, const Vector3& position, const Quaternion& rotation, const Vector3& scale)
        {
            if (!IsParticleSystemPath(path))
            {
                return;
            }

            const std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(path);
            if (!file)
            {
                WLOG("World model '" << m_name << "': cannot open particle system " << path);
                return;
            }

            io::StreamSource source(*file);
            io::Reader reader(source);
            ParticleSystemSerializer serializer;
            ParticleSystemParameters parameters;
            if (!serializer.Deserialize(parameters, reader))
            {
                WLOG("World model '" << m_name << "': cannot read particle system " << path);
                return;
            }

            const String name = m_name + "_particles" + std::to_string(m_particleCounter++);
            ParticleSystem* system = scene.CreateParticleEmitter(name);
            if (!system)
            {
                return;
            }

            system->SetSystemParameters(parameters);

            ParticleInstance instance;
            instance.system = system;
            instance.node = &scene.CreateSceneNode(name + "_node");
            instance.node->SetPosition(position);
            instance.node->SetOrientation(rotation);
            instance.node->SetScale(scale);

            if (m_parentNode)
            {
                static_cast<SceneNode*>(m_parentNode)->AddChild(*instance.node);
            }
            else
            {
                scene.GetRootSceneNode().AddChild(*instance.node);
            }

            instance.node->AttachObject(*system);
            system->Play();

            m_particleInstances.push_back(instance);
        };

        for (size_t groupIndex = 0; groupIndex < m_worldModel->GetGroupCount(); ++groupIndex)
        {
            if (const auto* group = m_worldModel->GetGroup(groupIndex))
            {
                for (const WorldModelMeshRef& meshRef : group->GetMeshRefs())
                {
                    if (meshRef.visible)
                    {
                        add(meshRef.meshPath, meshRef.position, meshRef.rotation, meshRef.scale);
                    }
                }
            }
        }

        const auto& doodads = m_worldModel->GetDoodads();
        const auto& doodadNames = m_worldModel->GetDoodadNames();
        for (const uint32 doodadIndex : GetActiveDoodadIndices())
        {
            const auto& doodad = doodads[doodadIndex];
            add(doodadNames[doodad.nameIndex], doodad.position, doodad.rotation, Vector3(doodad.scale, doodad.scale, doodad.scale));
        }

        for (const auto& kit : m_kits)
        {
            if (!kit)
            {
                continue;
            }

            for (const WorldModelMeshRef& prop : kit->props)
            {
                if (prop.visible)
                {
                    add(prop.meshPath, prop.position, prop.rotation, prop.scale);
                }
            }
        }
    }

    void WorldModelInstance::ClearParticleSystems(Scene* scene)
    {
        for (ParticleInstance& instance : m_particleInstances)
        {
            if (instance.system && instance.node)
            {
                instance.node->DetachObject(*instance.system);
            }

            if (scene)
            {
                if (instance.system)
                {
                    scene->DestroyParticleEmitter(*instance.system);
                }
                if (instance.node)
                {
                    scene->DestroySceneNode(*instance.node);
                }
            }

            instance.system = nullptr;
            instance.node = nullptr;
        }

        m_particleInstances.clear();
    }
}
