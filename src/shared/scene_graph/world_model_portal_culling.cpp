// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_model_portal_culling.h"
#include "world_model.h"
#include "camera.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
    bool PortalFrustum::IsPointInside(const Vector3& point) const
    {
        // A point is inside if it's on the positive side of all planes
        for (const Plane& plane : planes)
        {
            if (plane.GetDistance(point) < 0)
            {
                return false;
            }
        }
        return true;
    }

    bool PortalFrustum::IsVisible(const AABB& bbox) const
    {
        if (bbox.IsNull())
        {
            return false;
        }

        const Vector3 center = bbox.GetCenter();
        const Vector3 halfSize = bbox.GetExtents();

        // Check against all planes - if the box is entirely behind any plane, it's not visible
        for (const Plane& plane : planes)
        {
            if (plane.GetSide(center, halfSize) == Plane::NegativeSide)
            {
                return false;
            }
        }

        return true;
    }

    bool PortalFrustum::IsPortalVisible(const std::vector<Vector3>& vertices) const
    {
        if (vertices.empty())
        {
            return false;
        }

        // Check if all vertices are on the negative side of any single plane
        // If so, the portal is completely outside the frustum
        for (const Plane& plane : planes)
        {
            bool allOutside = true;
            for (const Vector3& v : vertices)
            {
                if (plane.GetDistance(v) >= 0)
                {
                    allOutside = false;
                    break;
                }
            }
            if (allOutside)
            {
                return false;
            }
        }

        // At least one vertex is on the positive side of each plane,
        // so the portal is at least partially visible
        return true;
    }

    PortalFrustum PortalFrustum::ClipThroughPortal(const std::vector<Vector3>& portalVertices) const
    {
        if (portalVertices.size() < 3)
        {
            return *this;
        }

        PortalFrustum newFrustum;
        newFrustum.origin = origin;

        // Compute portal center for validating plane normal directions
        Vector3 portalCenter(0, 0, 0);
        for (const Vector3& v : portalVertices)
        {
            portalCenter += v;
        }
        portalCenter /= static_cast<float>(portalVertices.size());

        // Build planes from the eye through each edge of the portal
        const size_t numVerts = portalVertices.size();
        for (size_t i = 0; i < numVerts; ++i)
        {
            const Vector3& v0 = portalVertices[i];
            const Vector3& v1 = portalVertices[(i + 1) % numVerts];

            Vector3 planeNormal = (v1 - v0).Cross(v0 - origin);
            const float length = planeNormal.GetLength();
            if (length < 0.0001f)
            {
                continue; // Degenerate edge, skip
            }
            planeNormal /= length;

            // The portal center must be on the positive side (inside the visible cone)
            if (planeNormal.Dot(portalCenter - origin) < 0)
            {
                planeNormal = -planeNormal;
            }

            newFrustum.planes.emplace_back(planeNormal, origin);
        }

        // The portal's own plane: only what lies beyond the portal, seen from the eye, is visible
        Vector3 portalNormal = (portalVertices[1] - portalVertices[0]).Cross(portalVertices[2] - portalVertices[0]);
        const float length = portalNormal.GetLength();
        if (length > 0.0001f)
        {
            portalNormal /= length;
            if (portalNormal.Dot(origin - portalVertices[0]) > 0)
            {
                portalNormal = -portalNormal;
            }
            newFrustum.planes.emplace_back(portalNormal, portalVertices[0]);
        }

        // Intersect with the frustum we came through
        for (const Plane& parentPlane : planes)
        {
            newFrustum.planes.push_back(parentPlane);
        }

        return newFrustum;
    }

    PortalFrustum PortalFrustum::FromCamera(const Camera& camera)
    {
        PortalFrustum frustum;
        frustum.origin = camera.GetDerivedPosition();

        Plane cameraPlanes[6];
        camera.ExtractFrustumPlanes(cameraPlanes);
        for (int i = 0; i < 6; ++i)
        {
            if (i != FrustumPlaneFar)
            {
                frustum.planes.push_back(cameraPlanes[i]);
            }
        }

        return frustum;
    }

    bool PortalInteriorView::CanSee(const AABB& bounds) const
    {
        if (!enclosed)
        {
            return true;
        }

        if (bounds.IsNull())
        {
            return false;
        }

        return std::any_of(rooms.begin(), rooms.end(), [&bounds](const AABB& room) { return room.Intersects(bounds); }) ||
            std::any_of(exteriorFrustums.begin(), exteriorFrustums.end(), [&bounds](const PortalFrustum& frustum) { return frustum.IsVisible(bounds); });
    }

    bool IsInPortalDoorway(const Vector3& point, const std::vector<Vector3>& portalVertices)
    {
        if (portalVertices.size() < 3)
        {
            return false;
        }

        Vector3 center(0, 0, 0);
        for (const Vector3& v : portalVertices)
        {
            center += v;
        }
        center /= static_cast<float>(portalVertices.size());

        Vector3 normal = (portalVertices[1] - portalVertices[0]).Cross(portalVertices[2] - portalVertices[0]);
        const float length = normal.GetLength();
        if (length < 0.0001f)
        {
            return false;
        }
        normal /= length;

        const float distance = normal.Dot(point - center);
        if (std::abs(distance) > PortalDoorwayDistance)
        {
            return false;
        }

        // Inside the outline, grown by the doorway distance: on the inner side of every edge
        const Vector3 onPlane = point - normal * distance;
        const size_t count = portalVertices.size();
        for (size_t i = 0; i < count; ++i)
        {
            const Vector3& v0 = portalVertices[i];
            const Vector3& v1 = portalVertices[(i + 1) % count];

            Vector3 inward = normal.Cross(v1 - v0);
            const float edgeLength = inward.GetLength();
            if (edgeLength < 0.0001f)
            {
                continue;
            }
            inward /= edgeLength;
            if (inward.Dot(center - v0) < 0)
            {
                inward = -inward;
            }

            if (inward.Dot(onPlane - v0) < -PortalDoorwayDistance)
            {
                return false;
            }
        }

        return true;
    }

    namespace
    {
        class PortalGroupCollector final
        {
        public:
            PortalGroupCollector(const WorldModel& model, const Matrix4& modelToWorld, std::vector<int32>& visibleGroups,
                std::vector<PortalFrustum>* exteriorFrustums)
                : m_model(model)
                , m_visibleGroups(visibleGroups)
                , m_exteriorFrustums(exteriorFrustums)
                , m_visible(model.GetGroupCount(), false)
                , m_onPath(model.GetGroupCount(), false)
                , m_modelToWorld(modelToWorld)
                , m_portalVertices(model.GetPortals().size())
                , m_portalTransformed(model.GetPortals().size(), false)
            {
            }

        public:
            void MarkVisible(const int32 groupIndex)
            {
                if (!m_visible[groupIndex])
                {
                    m_visible[groupIndex] = true;
                    m_visibleGroups.push_back(groupIndex);
                }
            }

            bool IsVisible(const int32 groupIndex) const
            {
                return m_visible[groupIndex];
            }

            /// A portal in world space (empty while it is closed), transformed once per pass and only if it is looked at.
            const std::vector<Vector3>& GetPortalVertices(const size_t portalIndex)
            {
                std::vector<Vector3>& vertices = m_portalVertices[portalIndex];
                if (!m_portalTransformed[portalIndex])
                {
                    m_portalTransformed[portalIndex] = true;
                    if (const auto& portal = m_model.GetPortals()[portalIndex]; portal && portal->IsActive())
                    {
                        vertices = portal->GetWorldVertices();
                        for (Vector3& vertex : vertices)
                        {
                            vertex = m_modelToWorld * vertex;
                        }
                    }
                }

                return vertices;
            }

            void Traverse(const int32 groupIndex, const PortalFrustum& frustum, const bool viaPortal = false)
            {
                if (groupIndex < 0 || groupIndex >= static_cast<int32>(m_onPath.size()) || m_onPath[groupIndex])
                {
                    return;
                }

                const WorldModelGroup* group = m_model.GetGroup(static_cast<size_t>(groupIndex));
                if (!group)
                {
                    return;
                }

                // Reaching the outside through a portal: everything beyond this world model is seen
                // through this frustum
                if (viaPortal && m_exteriorFrustums && group->IsExterior())
                {
                    m_exteriorFrustums->push_back(frustum);
                }

                MarkVisible(groupIndex);
                m_onPath[groupIndex] = true;

                for (const auto& portalRef : group->GetPortalRefs())
                {
                    const int32 target = portalRef.groupIndex;
                    if (target >= static_cast<int32>(m_onPath.size()) || m_onPath[target] ||
                        portalRef.portalIndex >= m_portalVertices.size())
                    {
                        continue;
                    }

                    const std::vector<Vector3>& vertices = GetPortalVertices(portalRef.portalIndex);
                    if (vertices.empty() || m_traversals >= MaxPortalTraversals)
                    {
                        continue;
                    }

                    if (IsInPortalDoorway(frustum.origin, vertices))
                    {
                        // Standing in the opening: narrowing through it would be degenerate
                        ++m_traversals;
                        Traverse(target, frustum, true);
                    }
                    else if (frustum.IsPortalVisible(vertices))
                    {
                        ++m_traversals;
                        Traverse(target, frustum.ClipThroughPortal(vertices), true);
                    }
                }

                m_onPath[groupIndex] = false;
            }

        private:
            const WorldModel& m_model;
            std::vector<int32>& m_visibleGroups;
            std::vector<PortalFrustum>* m_exteriorFrustums;
            std::vector<bool> m_visible;
            std::vector<bool> m_onPath;
            const Matrix4& m_modelToWorld;
            std::vector<std::vector<Vector3>> m_portalVertices;
            std::vector<bool> m_portalTransformed;
            uint32 m_traversals = 0;
        };

        /// Whether the eye can be in a group, see CollectVisiblePortalGroups.
        bool IsRoom(const WorldModelGroup& group)
        {
            return group.IsInterior() || !group.GetContainmentVolumes().empty();
        }

        /// Fills in what of the world outside the world models is in view, see PortalInteriorView::CanSee.
        void DescribeEnclosedView(const WorldModel& model, const Matrix4& modelToWorld, const std::vector<int32>& visibleGroups, PortalInteriorView& view)
        {
            view.enclosed = view.eyeInInterior;
            for (const int32 groupIndex : visibleGroups)
            {
                const WorldModelGroup& group = *model.GetGroup(static_cast<size_t>(groupIndex));
                if (group.IsExterior())
                {
                    continue;
                }

                if (!group.IsInterior() || (group.GetFlags() & WorldModelGroupFlags::Enclosed) == 0)
                {
                    view.enclosed = false;
                }

                if (!view.enclosed)
                {
                    view.rooms.clear();
                    return;
                }

                AABB room = group.GetBoundingBox();
                for (const ContainmentVolume& volume : group.GetContainmentVolumes())
                {
                    room.Combine(volume.boundingBox);
                }
                room.Transform(modelToWorld);

                const Vector3 margin(InteriorRoomMargin, InteriorRoomMargin, InteriorRoomMargin);
                view.rooms.emplace_back(room.min - margin, room.max + margin);
            }
        }
    }

    bool IsInWorldModelRoom(const WorldModel& model, const Matrix4& modelToWorld, const Vector3& point)
    {
        const Vector3 localPoint = modelToWorld.Inverse() * point;
        for (size_t i = 0; i < model.GetGroupCount(); ++i)
        {
            if (const WorldModelGroup* group = model.GetGroup(i); group && IsRoom(*group) && group->ContainsPoint(localPoint))
            {
                return true;
            }
        }

        return false;
    }

    WorldModelCullBounds GetWorldModelCullBounds(const WorldModel& model, const Matrix4& modelToWorld)
    {
        WorldModelCullBounds bounds;
        bounds.model.SetNull();
        bounds.rooms.SetNull();
        for (size_t i = 0; i < model.GetGroupCount(); ++i)
        {
            const WorldModelGroup* group = model.GetGroup(i);
            if (!group)
            {
                continue;
            }

            AABB box = group->GetBoundingBox();
            for (const ContainmentVolume& volume : group->GetContainmentVolumes())
            {
                box.Combine(volume.boundingBox);
            }

            bounds.model.Combine(box);
            if (IsRoom(*group))
            {
                bounds.rooms.Combine(box);
            }
        }

        for (AABB* box : { &bounds.model, &bounds.rooms })
        {
            if (!box->IsNull())
            {
                box->Transform(modelToWorld);
            }
        }

        return bounds;
    }

    bool IsWorldModelInView(const WorldModelCullBounds& bounds, const PortalFrustum& viewFrustum)
    {
        return bounds.model.IsNull() || bounds.model.Intersects(viewFrustum.origin) || viewFrustum.IsVisible(bounds.model);
    }

    void CollectVisiblePortalGroups(
        const WorldModel& model,
        const Matrix4& modelToWorld,
        const PortalFrustum& viewFrustum,
        std::vector<int32>& visibleGroups,
        PortalInteriorView* interiorView)
    {
        visibleGroups.clear();
        if (interiorView)
        {
            interiorView->eyeInInterior = false;
            interiorView->exteriorFrustums.clear();
            interiorView->enclosed = false;
            interiorView->rooms.clear();
        }

        const size_t groupCount = model.GetGroupCount();
        if (groupCount == 0)
        {
            return;
        }

        PortalGroupCollector collector(model, modelToWorld, visibleGroups, interiorView ? &interiorView->exteriorFrustums : nullptr);

        // The eye's rooms: every group containing it, and both sides of any doorway it stands in.
        // Group volumes are authored per room and may overlap where rooms meet, so picking a single
        // "best" group would credit the eye to the wrong room there - and that room's portals would
        // then hide the one the eye is really in.
        const Vector3 localEye = modelToWorld.Inverse() * viewFrustum.origin;
        //
        // A group without containment volumes is a room only when it is flagged interior. Outdoor
        // world models (a town) split their streets into exterior cells for frustum culling only,
        // and props (a lantern) often carry no flags at all: their bounding boxes must not shut the
        // eye in - a lantern's box would otherwise count as a doorless room around the camera and
        // hide every other world model. Such groups are seeded below like anything else outside.
        std::vector<int32> seeds;
        for (size_t i = 0; i < groupCount; ++i)
        {
            const WorldModelGroup* group = model.GetGroup(i);
            if (!group || !IsRoom(*group))
            {
                continue;
            }

            if (group->ContainsPoint(localEye))
            {
                seeds.push_back(static_cast<int32>(i));
            }
        }

        if (!seeds.empty())
        {
            if (interiorView)
            {
                // The eye is in rooms; it is "inside" - and the rest of the world is seen only through
                // their doors - when every one of them is flagged interior
                interiorView->eyeInInterior = std::all_of(seeds.begin(), seeds.end(), [&model](const int32 seed)
                {
                    const WorldModelGroup* group = model.GetGroup(static_cast<size_t>(seed));
                    return group && group->IsInterior();
                });
            }

            for (size_t i = 0; i < groupCount; ++i)
            {
                const WorldModelGroup* group = model.GetGroup(i);
                if (!group)
                {
                    continue;
                }

                for (const auto& portalRef : group->GetPortalRefs())
                {
                    if (portalRef.portalIndex < model.GetPortals().size() &&
                        IsInPortalDoorway(viewFrustum.origin, collector.GetPortalVertices(portalRef.portalIndex)))
                    {
                        seeds.push_back(static_cast<int32>(i));
                        break;
                    }
                }
            }
        }
        else
        {
            // Outside every room: anything exterior, and any room whose bounds are in view
            for (size_t i = 0; i < groupCount; ++i)
            {
                const WorldModelGroup* group = model.GetGroup(i);
                if (!group)
                {
                    continue;
                }

                AABB worldBounds = group->GetBoundingBox();
                worldBounds.Transform(modelToWorld);
                if (group->IsExterior() || viewFrustum.IsVisible(worldBounds))
                {
                    seeds.push_back(static_cast<int32>(i));
                }
            }
        }

        for (const int32 seed : seeds)
        {
            collector.Traverse(seed, viewFrustum);
        }

        if (interiorView)
        {
            DescribeEnclosedView(model, modelToWorld, visibleGroups, *interiorView);
        }

        // Last, so that such a group is neither a room in view nor a way out on its own
        for (size_t i = 0; i < groupCount; ++i)
        {
            const WorldModelGroup* group = model.GetGroup(i);
            if (group && (group->GetFlags() & WorldModelGroupFlags::AlwaysDraw) != 0)
            {
                collector.MarkVisible(static_cast<int32>(i));
            }
        }
    }
}
