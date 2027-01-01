#include "octree_scene.h"
#include "base/profiler.h"
#include "octree_node.h"
#include "camera.h"
#include "log/default_log_levels.h"

#include <algorithm>

namespace mmo
{
	// Implementation of CachedFrustumPlanes
	CachedFrustumPlanes::CachedFrustumPlanes(const Camera& camera)
		: farDistance(camera.GetFarClipDistance())
	{
		// Extract all frustum planes at once for caching
		camera.ExtractFrustumPlanes(&planes[0]);
	}

	AABBVisibility CachedFrustumPlanes::GetVisibility(const AABB& bound) const
	{
		if (bound.IsNull())
		{
			return aabb_visibility::None;
		}

		// Get center of the box
		const Vector3 center = bound.GetCenter();

		// Get the half-size of the box
		const Vector3 halfSize = bound.GetExtents();

		bool allInside = true;

		for (int plane = 0; plane < 6; ++plane)
		{
			// Skip far plane if infinite view frustum
			if (plane == FrustumPlaneFar && farDistance == 0)
				continue;
				
			// Check against each frustum plane
			const Plane::Side side = planes[plane].GetSide(center, halfSize);
			if (side == Plane::NegativeSide) return aabb_visibility::None;

			// We can't return now as the box could be later on the negative side of a plane.
			if (side == Plane::BothSides)
			{
				allInside = false;
			}
		}

		if (allInside)
		{
			return aabb_visibility::Full;
		}

		return aabb_visibility::Partial;
	}
	
	bool CachedFrustumPlanes::IsVisible(const AABB& bound) const
	{
		// Null boxes always invisible
		if (bound.IsNull()) return false;

		const Vector3 center = bound.GetCenter();
		const Vector3 halfSize = bound.GetExtents();

		// For each plane, see if all points are on the negative side
		// If so, object is not visible
		for (int plane = 0; plane < 6; ++plane)
		{
			// Skip far plane if infinite view frustum
			if (plane == FrustumPlaneFar && farDistance == 0)
				continue;

			Plane::Side side = planes[plane].GetSide(center, halfSize);
			if (side == Plane::NegativeSide)
			{
				return false;
			}
		}

		return true;
	}

	OctreeScene::OctreeScene()
	{
		const AABB bounds({ -17100.0f, -17100.0f, -17100.0f }, { 17100.0f, 17100.0f, 17100.0f });
		constexpr size_t maxDepth = 8;

		Init(bounds, maxDepth);
	}

	OctreeScene::OctreeScene(const AABB& box, const size_t maxDepth)
	{
		Init(box, maxDepth);
	}

	OctreeScene::~OctreeScene()
	{
		// Every OctreeNode unregisters itself from m_octree when it is destroyed. The scene nodes
		// are owned by the base Scene, whose members die after ours, so leaving them to ~Scene
		// would have each one walk an octant list after the octree was freed. Tear the scene
		// down while the octree is still alive. Scene::Clear, not the override: that one would
		// just build a fresh octree.
		Scene::Clear();
	}

	void OctreeScene::Clear()
	{
		Scene::Clear();
		Init(m_bounds, m_maxDepth);
	}

	void OctreeScene::Init(const AABB& box, const size_t maxDepth)
	{
		m_octree = std::make_unique<Octree>(nullptr);

		m_maxDepth = maxDepth;
		m_bounds = box;
		m_octree->m_box = box;

		const Vector3 min = box.min;
		const Vector3 max = box.max;
		m_octree->m_halfSize = (max - min) / 2.0f;
	}

	void OctreeScene::Resize(const AABB& box)
	{
		m_octree = std::make_unique<Octree>(nullptr);
		m_octree->m_box = box;
		m_bounds = box;

		const Vector3 min = box.min;
		const Vector3 max = box.max;
		m_octree->m_halfSize = (max - min) / 2.0f;
	}

	void OctreeScene::UpdateOctreeNode(OctreeNode& node)
	{
		const AABB& box = node.GetWorldAABB();

		if (box.IsNull())
		{
			return;
		}

		// Skip if octree has been destroyed (shutdown conditions)
		if (!m_octree)
		{
			return;
		}

		if (!node.GetOctant())
		{
			// if outside the octree, force into the root node.
			if (!node.IsInAABB(m_octree->m_box))
			{
				m_octree->AddNode(node);
			}
			else
			{
				AddOctreeNode(node, *m_octree);
			}

			return;
		}

		if (!node.IsInAABB(node.GetOctant()->m_box))
		{
			RemoveOctreeNode(node);

			//if outside the octree, force into the root node.
			if (!node.IsInAABB(m_octree->m_box))
			{
				m_octree->AddNode(node);
			}
			else
			{
				AddOctreeNode(node, *m_octree);
			}
		}
	}

	void OctreeScene::RemoveOctreeNode(OctreeNode& node) const
	{
		if (!m_octree)
		{
			return;
		}

		if (Octree* oct = node.GetOctant())
		{
			oct->RemoveNode(node);
		}

		node.SetOctant(nullptr);
	}
	void OctreeScene::AddOctreeNode(OctreeNode& node, Octree& octant, size_t depth)
	{
		if (!m_octree)
		{
			return;
		}

		const AABB& bx = node.GetWorldAABB();

		// Check if the entity spans multiple child octants
		// If so, place it at the current level instead of pushing it down
		bool spansMultipleOctants = false;

		if (depth < m_maxDepth && octant.IsTwiceSize(bx))
		{
			// Calculate which octants the entity would occupy
			const Vector3& octantMin = octant.m_box.min;
			const Vector3& octantMax = octant.m_box.max;
			const Vector3 octantCenter = (octantMin + octantMax) * 0.5f;

			// Check if entity spans across the center dividing planes
			const bool spansX = (bx.min.x < octantCenter.x) && (bx.max.x > octantCenter.x);
			const bool spansY = (bx.min.y < octantCenter.y) && (bx.max.y > octantCenter.y);
			const bool spansZ = (bx.min.z < octantCenter.z) && (bx.max.z > octantCenter.z);

			spansMultipleOctants = spansX || spansY || spansZ;
		}

		// If the octree is twice as big as the scene node AND the node doesn't span multiple octants,
		// add it to a child octant
		if (depth < m_maxDepth && octant.IsTwiceSize(bx) && !spansMultipleOctants)
		{
			int x, y, z;
			octant.GetChildIndices(bx, &x, &y, &z);

			if (!octant.m_children[x][y][z])
			{
				octant.m_children[x][y][z] = std::make_unique<Octree>(&octant);

				const Vector3& octantMin = octant.m_box.min;
				const Vector3& octantMax = octant.m_box.max;
				Vector3 min, max;

				if (x == 0)
				{
					min.x = octantMin.x;
					max.x = (octantMin.x + octantMax.x) / 2.0f;
				}
				else
				{
					min.x = (octantMin.x + octantMax.x) / 2.0f;
					max.x = octantMax.x;
				}

				if (y == 0)
				{
					min.y = octantMin.y;
					max.y = (octantMin.y + octantMax.y) / 2.0f;
				}
				else
				{
					min.y = (octantMin.y + octantMax.y) / 2.0f;
					max.y = octantMax.y;
				}

				if (z == 0)
				{
					min.z = octantMin.z;
					max.z = (octantMin.z + octantMax.z) / 2.0f;
				}
				else
				{
					min.z = (octantMin.z + octantMax.z) / 2.0f;
					max.z = octantMax.z;
				}

				octant.m_children[x][y][z]->m_box.min = min;
				octant.m_children[x][y][z]->m_box.max = max;
				octant.m_children[x][y][z]->m_halfSize = (max - min) / 2.0f;
			}

			AddOctreeNode(node, *octant.m_children[x][y][z], ++depth);
		}
		else
		{
			// Place the entity at this level (either because it's too large for children
			// or because it spans multiple octants)
			octant.AddNode(node);
		}
	}

	void OctreeScene::GatherVisibleLights(const Camera& camera, uint32 maxLights, std::vector<VisibleLightInfo>& visibleLights)
	{
		// Reset statistics
		m_lightRenderStats = LightRenderStats{};

		const auto& lights = GetLightMap();
		m_lightRenderStats.totalLightsInScene = static_cast<uint32>(lights.size());

		visibleLights.clear();
		visibleLights.reserve(lights.size());

		const Vector3 cameraPosition = camera.GetDerivedPosition();
		const float flickerTime = GetFlickerTime();

		// Cache frustum planes for efficient culling
		CachedFrustumPlanes cachedPlanes(camera);
		const PortalInteriorView* interiorView = GetEnclosedView(camera);

		// Gather all visible lights using cached frustum planes
		for (const auto& [name, light] : lights)
		{
			if (!light->IsVisible())
			{
				continue;
			}

			VisibleLightInfo info;
			info.light = light.get();
			info.type = light->GetType();
			info.color = Vector3(light->GetColor().x, light->GetColor().y, light->GetColor().z);
			info.intensity = light->GetFlickeredIntensity(flickerTime);
			info.range = light->GetRange();
			info.castsShadows = light->IsCastingShadows();
			info.fogScattering = light->GetFogScattering();

			// Handle different light types
			if (info.type == LightType::Directional)
			{
				// Directional lights are always visible (no position-based culling)
				info.position = Vector3::Zero;
				info.direction = light->GetDerivedDirection();
				info.innerConeAngle = 0.0f;
				info.outerConeAngle = 0.0f;
				info.priority = 1000.0f;  // Directional lights have highest priority
				++m_lightRenderStats.directionalLights;
			}
			else
			{
				info.position = light->GetDerivedPosition();

				// Frustum culling for point and spot lights using cached planes
				// Create a bounding box for the light's sphere of influence
				const Vector3 halfExtent(info.range, info.range, info.range);
				AABB lightBounds(info.position - halfExtent, info.position + halfExtent);

				if (!cachedPlanes.IsVisible(lightBounds))
				{
					continue;  // Light is outside the view frustum
				}

				if (interiorView && !interiorView->CanSee(lightBounds))
				{
					continue;  // Light reaches nothing that is seen from inside the rooms
				}

				if (info.type == LightType::Point)
				{
					info.direction = Vector3(0.0f, -1.0f, 0.0f);  // Default direction for point lights
					info.innerConeAngle = 0.0f;
					info.outerConeAngle = 0.0f;
					++m_lightRenderStats.pointLights;
				}
				else // Spot light
				{
					info.direction = light->GetDerivedDirection();
					info.innerConeAngle = light->GetInnerConeAngle();
					info.outerConeAngle = light->GetOuterConeAngle();
					++m_lightRenderStats.spotLights;
				}

				// Calculate priority based on distance and range
				info.priority = CalculateLightPriority(*light, cameraPosition);
			}

			if (info.castsShadows)
			{
				++m_lightRenderStats.shadowCastingLights;
			}

			visibleLights.push_back(info);
		}

		m_lightRenderStats.visibleLights = static_cast<uint32>(visibleLights.size());

		// Sort by priority (higher priority first)
		// Directional lights always come first, then by calculated priority
		std::sort(visibleLights.begin(), visibleLights.end(), 
			[](const VisibleLightInfo& a, const VisibleLightInfo& b)
			{
				// Directional lights always first
				if (a.type == LightType::Directional && b.type != LightType::Directional)
				{
					return true;
				}
				if (a.type != LightType::Directional && b.type == LightType::Directional)
				{
					return false;
				}
				// Then sort by priority (higher first)
				return a.priority > b.priority;
			});

		// Limit the number of lights if requested
		if (maxLights > 0 && visibleLights.size() > maxLights)
		{
			visibleLights.resize(maxLights);
		}

		m_lightRenderStats.lightsRendered = static_cast<uint32>(visibleLights.size());
	}

	void OctreeScene::FindVisibleObjects(Camera& camera, VisibleObjectsBoundsInfo& visibleObjectBounds, bool onlyShadowCasters)
	{
		PROFILE_SCOPE("FindVisibleObjects");

		GetRenderQueue().Clear();

		// Cache the camera frustum planes for this frame to avoid recomputing them
		CachedFrustumPlanes cachedPlanes(camera);
		
		// Walk the octree, adding all visible Octree nodes to the render queue
		WalkOctree(camera, GetRenderQueue(), *m_octree, visibleObjectBounds, false, onlyShadowCasters, cachedPlanes);
	}

	void OctreeScene::WalkOctree(Camera& camera, RenderQueue& queue, Octree& octant, 
		VisibleObjectsBoundsInfo& visibleBounds, const bool foundVisible, 
		const bool onlyShadowCasters, const CachedFrustumPlanes& cachedPlanes)
	{
		if (octant.GetNumNodes() == 0)
		{
			return;
		}

		// Determine visibility using cached frustum planes
		AABBVisibility v = aabb_visibility::None;
		if (foundVisible)
		{
			v = aabb_visibility::Full;
		}
		else if (&octant == m_octree.get())
		{
			v = aabb_visibility::Partial;
		}
		else
		{
			AABB box;
			octant.GetCullBounds(box);
			v = cachedPlanes.GetVisibility(box);
		}

		// Not visible, nothing to do
		if (v == aabb_visibility::None)
		{
			return;
		}

		// From inside enclosed rooms most of the world is out of sight, whatever the frustum says. The root
		// also holds the nodes outside the octree, so it is never culled.
		const PortalInteriorView* interiorView = queue.GetInteriorView();
		if (interiorView && &octant != m_octree.get())
		{
			AABB box;
			octant.GetCullBounds(box);
			if (!interiorView->CanSee(box))
			{
				return;
			}
		}

		// Add stuff to be rendered
		bool vis = true;

		// Process nodes in this octant
		auto it = octant.m_nodes.begin();
		while (it != octant.m_nodes.end())
		{
			OctreeNode* sn = *it;

			// if this octree is partially visible, manually cull all
			// scene nodes attached directly to this level.
			if (v == aabb_visibility::Partial)
			{
				vis = cachedPlanes.IsVisible(sn->GetWorldAABB());
			}

			if (vis)
			{
				sn->AddToRenderQueue(camera, queue, visibleBounds, onlyShadowCasters);
			}

			++it;
		}

		// Recursively process child octants
		const bool childFoundVisible = (v == aabb_visibility::Full);
		
		// Calculate camera position relative to octant center for front-to-back traversal
		const Vector3 octantCenter = (octant.m_box.min + octant.m_box.max) * 0.5f;
		const Vector3 camPos = camera.GetDerivedPosition();
		const bool camIsInFront[3] = {
			camPos.x <= octantCenter.x,
			camPos.y <= octantCenter.y,
			camPos.z <= octantCenter.z
		};

		// Visit children in front-to-back order based on camera position
		// This improves culling efficiency by processing closer nodes first
		for (int i = 0; i < 2; ++i)
		{
			const int x = camIsInFront[0] ? i : 1 - i;
			for (int j = 0; j < 2; ++j)
			{
				const int y = camIsInFront[1] ? j : 1 - j;
				for (int k = 0; k < 2; ++k)
				{
					const int z = camIsInFront[2] ? k : 1 - k;
					
					if (Octree* child = octant.m_children[x][y][z].get())
					{
						WalkOctree(camera, queue, *child, visibleBounds, childFoundVisible, onlyShadowCasters, cachedPlanes);
					}
				}
			}
		}
	}

	void OctreeScene::GatherShadowCasters(const AABB& worldRegion, std::vector<MovableObject*>& outCasters)
	{
		outCasters.clear();

		if (!m_octree || worldRegion.IsNull())
		{
			return;
		}

		GatherShadowCastersRecursive(*m_octree, worldRegion, outCasters);
	}

	void OctreeScene::GatherShadowCastersRecursive(Octree& octant, const AABB& worldRegion, std::vector<MovableObject*>& outCasters) const
	{
		if (octant.GetNumNodes() == 0)
		{
			return;
		}

		// Cull the whole octant against the region (loosened cull bounds, matching WalkOctree).
		AABB octantBounds;
		octant.GetCullBounds(octantBounds);
		if (!worldRegion.Intersects(octantBounds))
		{
			return;
		}

		// Collect shadow casters attached to scene nodes in this octant. Per-cascade frustum culling
		// and small-object culling happen later in RenderShadowCasters; here we only need the
		// camera-independent filters (own visibility + casts-shadows + region overlap).
		for (OctreeNode* sn : octant.m_nodes)
		{
			const uint32 numObjects = sn->GetNumAttachedObjects();
			for (uint32 i = 0; i < numObjects; ++i)
			{
				MovableObject* obj = sn->GetAttachedObject(i);
				if (!obj || !obj->ShouldBeVisible() || !obj->IsCastingShadows())
				{
					continue;
				}

				if (!worldRegion.Intersects(obj->GetWorldBoundingBox(true)))
				{
					continue;
				}

				outCasters.push_back(obj);
			}
		}

		for (int x = 0; x < 2; ++x)
		{
			for (int y = 0; y < 2; ++y)
			{
				for (int z = 0; z < 2; ++z)
				{
					if (Octree* child = octant.m_children[x][y][z].get())
					{
						GatherShadowCastersRecursive(*child, worldRegion, outCasters);
					}
				}
			}
		}
	}

	std::unique_ptr<SceneNode> OctreeScene::CreateSceneNodeImpl()
	{
		return std::make_unique<OctreeNode>(*this);
	}

	std::unique_ptr<SceneNode> OctreeScene::CreateSceneNodeImpl(const String& name)
	{
		return std::make_unique<OctreeNode>(*this, name);
	}

	std::unique_ptr<OctreeRaySceneQuery> OctreeScene::CreateOctreeRayQuery(const Ray& ray)
	{
		auto query = std::make_unique<OctreeRaySceneQuery>(*this);
		query->SetRay(ray);
		return query;
	}

	std::unique_ptr<OctreeAABBSceneQuery> OctreeScene::CreateOctreeAABBQuery(const AABB& box)
	{
		auto query = std::make_unique<OctreeAABBSceneQuery>(*this);
		query->SetBox(box);

		return query;
	}

	std::unique_ptr<RaySceneQuery> OctreeScene::CreateRayQuery(const Ray& ray)
	{
		return CreateOctreeRayQuery(ray);
	}

	std::unique_ptr<AABBSceneQuery> OctreeScene::CreateAABBQuery(const AABB& box)
	{
		return CreateOctreeAABBQuery(box);
	}

	// Implementation of OctreeRaySceneQuery
	OctreeRaySceneQuery::OctreeRaySceneQuery(OctreeScene& scene)
		: RaySceneQuery(scene)
		, m_octreeScene(scene)
	{
	}

	void OctreeRaySceneQuery::Execute(RaySceneQueryListener& listener)
	{
		if (!m_octreeScene.m_octree)
		{
			return;
		}

		// Start the recursive octree traversal from the root
		WalkOctreeForRay(listener, *m_octreeScene.m_octree, GetRay());
	}
	bool OctreeRaySceneQuery::WalkOctreeForRay(RaySceneQueryListener& listener, Octree& octant, const Ray& ray)
	{
		// Early exit if this octant has no nodes
		if (octant.GetNumNodes() == 0)
		{
			return true;
		}

		// Test the ray against the octant's loosened bounds, never its tight box: a node may hang out
		// of its octant by up to half the octant's size (see OctreeNode::IsInAABB). The root holds
		// every node outside the octree as well, so it is never culled.
		if (&octant != m_octreeScene.m_octree.get())
		{
			AABB octantBounds;
			octant.GetCullBounds(octantBounds);
			if (!ray.IntersectsAABB(octantBounds).first)
			{
				return true; // Ray doesn't intersect this octant, continue with siblings
			}
		}

		// Test all nodes directly attached to this octant
		for (OctreeNode* node : octant.m_nodes)
		{
			// Check all MovableObjects attached to this scene node
			const uint32 numObjects = node->GetNumAttachedObjects();
			for (uint32 i = 0; i < numObjects; ++i)
			{
				MovableObject* movableObj = node->GetAttachedObject(i);
				if (!movableObj)
				{
					continue;
				}

				// Debug notification if enabled
				if (IsDebuggingHitTestResults())
				{
					listener.NotifyObjectChecked(*movableObj);
				}

				// Apply type and query mask filters
				if ((movableObj->GetTypeFlags() & GetQueryTypeMask()) == 0)
				{
					continue;
				}

				if ((movableObj->GetQueryFlags() & GetQueryMask()) == 0)
				{
					continue;
				}

				// Test intersection with the object's world bounding box
				const auto objIntersection = ray.IntersectsAABB(movableObj->GetWorldBoundingBox(true));
				if (!objIntersection.first)
				{
					continue;
				}

				// Report the hit to the listener
				if (!listener.QueryResult(*movableObj, objIntersection.second))
				{
					return false; // Listener requested early termination
				}
			}
		}
		// Recursively process child octants
		// Optimize traversal order based on ray direction for better early termination
		const Vector3& rayDir = ray.GetDirection();
		
		// Determine traversal order based on ray direction
		// Visit octants in the direction the ray is traveling for better culling
		const bool rayGoesPositiveX = rayDir.x > 0.0f;
		const bool rayGoesPositiveY = rayDir.y > 0.0f;
		const bool rayGoesPositiveZ = rayDir.z > 0.0f;

		for (int i = 0; i < 2; ++i)
		{
			const int x = rayGoesPositiveX ? i : 1 - i;
			for (int j = 0; j < 2; ++j)
			{
				const int y = rayGoesPositiveY ? j : 1 - j;
				for (int k = 0; k < 2; ++k)
				{
					const int z = rayGoesPositiveZ ? k : 1 - k;
					
					if (Octree* child = octant.m_children[x][y][z].get())
					{
						if (!WalkOctreeForRay(listener, *child, ray))
						{
							return false; // Early termination requested
						}
					}
				}
			}
		}

		return true; // Continue processing
	}

	// Implementation of OctreeAABBSceneQuery
	OctreeAABBSceneQuery::OctreeAABBSceneQuery(OctreeScene& scene)
		: AABBSceneQuery(scene)
		, m_octreeScene(scene)
	{
	}

	void OctreeAABBSceneQuery::Execute(SceneQueryListener& listener)
	{
		if (!m_octreeScene.m_octree)
		{
			return;
		}

		// Start the recursive octree traversal from the root
		WalkOctreeForAABB(listener, *m_octreeScene.m_octree, GetBox());
	}

	void OctreeAABBSceneQuery::WalkOctreeForAABB(SceneQueryListener& listener, Octree& octant, const AABB& queryAABB)
	{
		// Early exit if this octant has no nodes
		if (octant.GetNumNodes() == 0)
		{
			return;
		}

		// Test the query against the octant's loosened bounds, never its tight box: a node may hang
		// out of its octant by up to half the octant's size (see OctreeNode::IsInAABB), and the
		// collision sweeps that run through here then miss it - terrain pages grow tile by tile after
		// they were placed, so the player fell through the ground at page borders. The root holds
		// every node outside the octree as well, so it is never culled.
		if (&octant != m_octreeScene.m_octree.get())
		{
			AABB octantBounds;
			octant.GetCullBounds(octantBounds);
			if (!queryAABB.Intersects(octantBounds))
			{
				return; // No intersection with this octant, skip it
			}
		}

		// Test all nodes directly attached to this octant
		for (OctreeNode* node : octant.m_nodes)
		{
			// Check all MovableObjects attached to this scene node
			const uint32 numObjects = node->GetNumAttachedObjects();
			for (uint32 i = 0; i < numObjects; ++i)
			{
				MovableObject* movableObj = node->GetAttachedObject(i);
				if (!movableObj)
				{
					continue;
				}

				// Apply type and query mask filters
				if ((movableObj->GetTypeFlags() & GetQueryTypeMask()) == 0)
				{
					continue;
				}

				if ((movableObj->GetQueryFlags() & GetQueryMask()) == 0)
				{
					continue;
				}

				const AABB& worldBounds = movableObj->GetWorldBoundingBox(true);

				// Test intersection with the object's world bounding box
				if (!queryAABB.Intersects(worldBounds))
				{
					continue;
				}

				// Report the hit to the listener
				listener.QueryResult(*movableObj);
			}
		}

		// Recursively process child octants
		for (int x = 0; x < 2; ++x)
		{
			for (int y = 0; y < 2; ++y)
			{
				for (int z = 0; z < 2; ++z)
				{
					if (Octree* child = octant.m_children[x][y][z].get())
					{
						WalkOctreeForAABB(listener, *child, queryAABB);
					}
				}
			}
		}
	}
}
