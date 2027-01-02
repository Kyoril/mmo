// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "entity.h"

#include "animation_state.h"
#include "scene_graph/scene.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/scene_node.h"
#include "skeleton_instance.h"
#include "skinned_shadow_caster.h"
#include "skinned_shadow_geometry.h"
#include "tag_point.h"
#include "base/profiler.h"
#include "math/capsule.h"
#include "math/collision.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "math/ray.h"

namespace mmo
{
	Entity::Entity()
		: MovableObject()
	{
		TODO("Implement");
	}

	Entity::Entity(const String& name, MeshPtr mesh)
		: MovableObject(name)
		, m_mesh(std::move(mesh))
	{
		Initialize();
	}

	Entity::~Entity()
	{
		// Detach any objects still attached to our bones so they don't try to
		// reference this (now dying) entity from their own destructors. Without
		// this, an object attached to a bone (e.g. a Light) keeps a dangling
		// TagPoint/Entity pointer and crashes in ~MovableObject() if it outlives us.
		DetachAllObjectsImpl();
	}

	void Entity::ResetSubEntities()
	{
		if (!m_mesh)
		{
			return;
		}

		uint16 index = 0;

		for (const auto& subEntity : m_subEntities)
		{
			subEntity->SetVisible(m_mesh->GetSubMesh(index).IsVisibleByDefault());
			subEntity->SetMaterial(m_mesh->GetSubMesh(index).GetMaterial());
			index++;
		}
	}

	SubEntity* Entity::GetSubEntity(const uint16 index) const
	{
		ASSERT(index <= m_subEntities.size());
		return m_subEntities[index].get();
	}

	SubEntity* Entity::GetSubEntity(const String& name) const
	{
		if (!m_mesh) return nullptr;

		const int32 index = m_mesh->GetSubMeshIndex(name);
		if (index < 0)
		{
			return nullptr;
		}

		return GetSubEntity(static_cast<uint16>(index));
	}

	uint32 Entity::GetNumSubEntities() const
	{
		return static_cast<uint32>(m_subEntities.size());
	}

	AnimationState* Entity::GetAnimationState(const String& name) const
	{
		if (!m_animationStates)
		{
			return nullptr;
		}

		return m_animationStates->GetAnimationState(name);
	}

	bool Entity::HasAnimationState(const String& name) const
	{
		if (!m_animationStates)
		{
			return false;
		}

		return m_animationStates->HasAnimationState(name);
	}

	AnimationStateSet* Entity::GetAllAnimationStates() const
	{
		return m_animationStates.get();
	}

	void Entity::SetMesh(MeshPtr mesh)
	{
		m_initialized = false;

		// The tag points die with the skeleton instance: let go of everything on the bones first, or it
		// keeps a dangling parent node. The owners decide what goes back on the new skeleton.
		DetachAllObjectsImpl();

		m_animationStates.reset();
		m_skeleton.reset();
		m_boneMatrices.clear();
		m_shadowCaster.reset();
		m_subEntities.clear();
		m_shadowSubEntities.clear();
		m_hasPartViewDistances = false;

		m_mesh = mesh;

		// Invalidate animation cache since we're changing the mesh/skeleton
		InvalidateAnimationCache();

		Initialize();
	}

	void Entity::SetOpacity(const float opacity)
	{
		MovableObject::SetOpacity(opacity);
		for (const auto& [name, child] : m_childObjects)
		{
			child->SetOpacity(opacity);
		}
	}

	void Entity::SetCameraOpacity(const float opacity)
	{
		MovableObject::SetCameraOpacity(opacity);
		for (const auto& [name, child] : m_childObjects)
		{
			child->SetCameraOpacity(opacity);
		}
	}

	void Entity::PopulateRenderQueue(RenderQueue& renderQueue)
	{
		if (m_opacity <= 0.0f)
		{
			return;
		}

		// What only the camera is too close to still casts its whole shadow
		const float opacity = renderQueue.IsQueueingShadowCasters() ? m_opacity : m_opacity * m_cameraOpacity;
		if (opacity <= 0.0f)
		{
			// Emitters on its bones keep moving along, even if no shadow pass poses the figure
			if (HasSkeleton() && !m_childObjects.empty())
			{
				UpdateAnimations();
			}
			return;
		}

		SkinnedShadowGeometry* shadowGeometry = nullptr;
		if (renderQueue.IsMergingFigureParts() && HasSkeleton() && m_opacity >= 1.0f)
		{
			shadowGeometry = m_mesh->GetSkinnedShadowGeometry();
		}

		if (shadowGeometry)
		{
			if (!m_shadowCaster)
			{
				m_shadowCaster = std::make_unique<SkinnedShadowCaster>();
			}
			m_shadowCaster->Begin(*shadowGeometry);
		}

		const bool useShadowParts = renderQueue.IsJoiningModelShadows() && !m_shadowSubEntities.empty() && m_opacity >= 1.0f;
		if (useShadowParts)
		{
			for (const auto& shadowPart : m_shadowSubEntities)
			{
				renderQueue.AddRenderable(*shadowPart, GetRenderQueueGroup());
			}
		}

		uint16 part = 0;
		for (const auto& subEntity : m_subEntities)
		{
			const uint16 index = part++;
			if (useShadowParts && subEntity->GetSubMesh().IsInShadowSubMesh())
			{
				continue;
			}

			if (m_partViewDistance > 0.0f)
			{
				const float maxDistance = subEntity->GetSubMesh().GetMaxViewDistance();
				if (maxDistance > 0.0f && m_partViewDistance > maxDistance)
				{
					continue;
				}
			}

			if (!subEntity->IsVisible() || (shadowGeometry && m_shadowCaster->Add(*subEntity, index)))
			{
				continue;
			}

			uint8 renderQueueGroup = GetRenderQueueGroup();
			if (const MaterialPtr& material = subEntity->GetMaterialRef(); material && material->IsTranslucent())
			{
				renderQueueGroup += 10;
			}
			else if (opacity < 1.0f)
			{
				renderQueueGroup = Fading;
			}

			renderQueue.AddRenderable(*subEntity, renderQueueGroup);
		}

		if (shadowGeometry)
		{
			m_shadowCaster->Queue(renderQueue, GetRenderQueueGroup());
		}

		if (HasSkeleton())
		{
			// Defer bone-matrix evaluation to the scene's batched pass (parallel across all
			// skinned entities queued this render pass). Entities with bone attachments stay
			// on the synchronous main-thread path: updating their tag points touches the
			// shared scene graph (parent scene node reads, NotifyMoved signals), which is not
			// worker-safe. Same for entities that are not part of a scene.
			if (Scene* scene = GetScene(); scene != nullptr && m_childObjects.empty())
			{
				if (NeedsAnimationUpdate())
				{
					scene->QueueAnimationUpdate(*this);
				}
			}
			else
			{
				UpdateAnimations();
			}

			for (const auto& childIt : m_childObjects)
			{
				if (const bool visible = childIt.second->ShouldBeVisible())
				{
					childIt.second->PopulateRenderQueue(renderQueue);
				}
			}
		}
	}

	void Entity::SetMaterial(const MaterialPtr& material)
	{
		for (auto& subEntity : m_subEntities)
		{
			subEntity->SetMaterial(material);
		}

		// The joined parts were chosen by the materials of the mesh
		m_shadowSubEntities.clear();
	}

	TagPoint* Entity::AttachObjectToBone(const String& boneName, MovableObject& pMovable, const Quaternion& offsetOrientation, const Vector3& offsetPosition)
	{
		ASSERT(!m_childObjects.contains(pMovable.GetName()));
		ASSERT(!pMovable.IsAttached());
		ASSERT(HasSkeleton());

		Bone* bone = m_skeleton->GetBone(boneName);
		ASSERT(bone);

		TagPoint* tp = m_skeleton->CreateTagPointOnBone(*bone, offsetOrientation, offsetPosition);
		tp->SetParentEntity(this);
		tp->SetChildObject(&pMovable);

		AttachObjectImpl(pMovable, *tp);
		pMovable.SetCameraOpacity(m_cameraOpacity);

		// Trigger update of bounding box if necessary
		if (m_parentNode)
		{
			m_parentNode->NeedUpdate();
		}
		
		return tp;
	}

	MovableObject* Entity::DetachObjectFromBone(const String& movableName)
	{
		if (const auto it = m_childObjects.find(movableName); it != m_childObjects.end())
		{
			MovableObject* obj = it->second;
			DetachObjectImpl(*obj);
			m_childObjects.erase(it);

			if (m_parentNode)
			{
				m_parentNode->NeedUpdate();
			}

			return obj;
		}

		return nullptr;
	}

	void Entity::DetachObjectFromBone(const MovableObject& obj)
	{
		if (const auto it = m_childObjects.find(obj.GetName()); it != m_childObjects.end())
		{
			DetachObjectImpl(*it->second);
			m_childObjects.erase(it);

			if (m_parentNode)
			{
				m_parentNode->NeedUpdate();
			}
		}
	}

	void Entity::DetachAllObjectsFromBone()
	{
		DetachAllObjectsImpl();

		if (m_parentNode)
		{
			m_parentNode->NeedUpdate();
		}
	}
	
	bool Entity::NeedsAnimationUpdate() const
	{
		if (!m_skeleton || !m_animationStates)
		{
			return false;
		}

		const uint64 currentAnimationFrame = m_animationStates->GetDirtyFrameNumber();
		return m_lastAnimationUpdateFrame != currentAnimationFrame || m_animationsNeedUpdate;
	}

	void Entity::PrepareAnimationSampling()
	{
		ASSERT(m_skeleton);
		ASSERT(m_animationStates);

		// Animations are shared between entities using the same skeleton — build their lazy
		// sampling caches here on the main thread so ComputeBoneMatrices only reads them.
		m_skeleton->PrepareAnimationsForSampling(*m_animationStates);

		const size_t requiredSize = static_cast<size_t>(m_skeleton->GetNumBones());
		if (m_boneMatrices.size() != requiredSize)
		{
			m_boneMatrices.resize(requiredSize, Matrix4::Identity);
			m_boneMatrixBuffer = GraphicsDevice::Get().CreateConstantBuffer(sizeof(Matrix4) * requiredSize, m_boneMatrices.data());
		}
	}

	void Entity::ComputeBoneMatrices()
	{
		PROFILE_SCOPE("Entity::ComputeBoneMatrices");

		ASSERT(m_skeleton);
		ASSERT(m_animationStates);

		// Apply animation states to the per-entity skeleton instance and evaluate the pose.
		m_skeleton->SetAnimationState(*m_animationStates);
		m_skeleton->GetBoneMatrices(m_boneMatrices.data());

		// Update cache information
		m_lastAnimationUpdateFrame = m_animationStates->GetDirtyFrameNumber();
		m_animationsNeedUpdate = false;
	}

	void Entity::UploadBoneMatrices()
	{
		if (m_boneMatrixBuffer)
		{
			m_boneMatrixBuffer->Update(m_boneMatrices.data());
		}
	}

	bool Entity::VerifySerialBoneMatrices()
	{
		const std::vector<Matrix4> parallelResult = m_boneMatrices;
		ComputeBoneMatrices();

		return parallelResult.size() == m_boneMatrices.size() &&
			(parallelResult.empty() ||
				std::memcmp(parallelResult.data(), m_boneMatrices.data(),
					parallelResult.size() * sizeof(Matrix4)) == 0);
	}

	void Entity::UpdateAnimations()
	{
		PROFILE_SCOPE("Entity::UpdateAnimations");

		ASSERT(m_skeleton);
		ASSERT(m_animationStates);

		if (!NeedsAnimationUpdate())
		{
			// Animations are already up to date for this frame
			return;
		}

		PrepareAnimationSampling();
		ComputeBoneMatrices();
		UploadBoneMatrices();
	}

	void Entity::AttachObjectImpl(MovableObject& pMovable, TagPoint& pAttachingPoint)
	{
		assert(!m_childObjects.contains(pMovable.GetName()));

		m_childObjects[pMovable.GetName()] = &pMovable;
		pMovable.NotifyAttachmentChanged(&pAttachingPoint, true);
	}

	void Entity::DetachObjectImpl(MovableObject& pObject) const
	{
		auto tp = static_cast<TagPoint*>(pObject.GetParentNode());

		// free the TagPoint so we can reuse it later
		m_skeleton->FreeTagPoint(*tp);
		pObject.NotifyAttachmentChanged(nullptr);
	}

	void Entity::DetachAllObjectsImpl()
	{
		for (auto& [name, obj] : m_childObjects)
		{
			DetachObjectImpl(*obj);
		}

		m_childObjects.clear();
	}

	void Entity::SetCurrentCamera(Camera& cam)
	{
		MovableObject::SetCurrentCamera(cam);

		m_partViewDistance = 0.0f;
		m_leftOutOfDepthPrepass = false;
		if (m_hasPartViewDistances)
		{
			const float distance = std::sqrt(GetSquaredRenderingDepth(cam));
			m_partViewDistance = distance / std::max(cam.GetRenderingDistanceScale(), 0.01f);

			const float prepassDistance = Scene::GetDepthPrepassDistance();
			m_leftOutOfDepthPrepass = prepassDistance > 0.0f && (!IsCastingShadows() || distance > prepassDistance);
		}
	}

	void Entity::ClearRenderingDistanceCull()
	{
		MovableObject::ClearRenderingDistanceCull();
		m_partViewDistance = 0.0f;
		m_leftOutOfDepthPrepass = false;
	}

	void Entity::BuildSubEntityList(const MeshPtr& mesh, SubEntities& subEntities)
	{
		const uint16 numSubMeshes = mesh->GetSubMeshCount();

		for (uint16 i = 0; i < numSubMeshes; ++i)
		{
			auto& subMesh = m_mesh->GetSubMesh(i);
			subEntities.emplace_back(std::make_unique<SubEntity>(*this, subMesh));
			m_hasPartViewDistances |= subMesh.GetMaxViewDistance() > 0.0f;
		}

		for (const auto& shadowSubMesh : mesh->GetShadowSubMeshes())
		{
			m_shadowSubEntities.emplace_back(std::make_unique<SubEntity>(*this, *shadowSubMesh));
		}
	}

	void Entity::Initialize()
	{
		if (m_initialized)
		{
			return;
		}
        
        if (!m_mesh)
        {
            return;
        }

		m_boneMatrices.clear();

		BuildSubEntityList(m_mesh, m_subEntities);

		if (m_mesh->HasSkeleton())
		{
			m_skeleton = std::make_shared<SkeletonInstance>(m_mesh->GetSkeleton());
			m_animationStates = std::make_shared<AnimationStateSet>();
			m_skeleton->InitAnimationState(*m_animationStates);

			m_skeleton->Load();

			// Invalidate animation cache since we're initializing new animations
			InvalidateAnimationCache();
		}

		if (m_parentNode)
		{
			m_parentNode->NeedUpdate();
		}

		m_initialized = true;
	}

	void Entity::DeInitialize()
	{
		if (!m_initialized)
		{
			return;
		}

		m_skeleton = nullptr;

		// TODO: Extra cleanup
		m_childObjects.clear();
		
		m_initialized = false;
	}

	const String& Entity::GetMovableType() const
	{
		static String EntityType = "Entity";
		return EntityType;
	}

	const AABB& Entity::GetBoundingBox() const
	{
		ASSERT(m_mesh);
		
		// TODO: For now, return mesh bounds. This needs to be fixed to handle transforms properly
		// The real issue is that scaled entities need world-space bounds for proper octree queries
		return m_mesh->GetBounds();
	}

	float Entity::GetBoundingRadius() const
	{
		ASSERT(m_mesh);
		return m_mesh->GetBoundRadius();
	}

	void Entity::VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables)
	{
		for(const auto& subEntity : m_subEntities)
		{
			visitor.Visit(*subEntity, 0, false);
		}
	}

	bool Entity::TestCapsuleCollision(const Capsule& capsule, std::vector<CollisionResult>& results) const
	{
		ASSERT(IsCollidable());

		const auto& collisionTree = m_mesh->GetCollisionTree();
		if (collisionTree.IsEmpty())
		{
			return false;
		}

		// For non-uniform scaling, it's more accurate to transform mesh vertices to world space
		// rather than trying to handle ellipsoid-shaped capsules in local space
		const Matrix4 worldTransform = GetParentNodeFullTransform();
		
		// Keep capsule in world space - no transformation needed

		// Use stack-based traversal for optimal performance
		struct StackEntry
		{
			uint32 nodeIndex;
		};

		constexpr int maxStackSize = 64;
		StackEntry stack[maxStackSize];
		int stackCount = 1;
		stack[0] = { 0 }; // Start with root node

		bool foundCollision = false;

		const auto& nodes = collisionTree.GetNodes();
		const auto& vertices = collisionTree.GetVertices();
		const auto& indices = collisionTree.GetIndices();

		while (stackCount > 0 && stackCount < maxStackSize)
		{
			// Pop node from stack
			const StackEntry current = stack[--stackCount];
			
			if (current.nodeIndex >= nodes.size())
			{
				continue;
			}

			const auto& node = nodes[current.nodeIndex];

			// Transform node bounds to world space for AABB test
			// For non-uniform scaling, we need to transform all 8 corners and rebuild the AABB
			const Vector3& localMin = node.bounds.min;
			const Vector3& localMax = node.bounds.max;
			
			// Transform all 8 corners of the local AABB
			Vector3 corners[8] = {
				worldTransform * Vector3(localMin.x, localMin.y, localMin.z),
				worldTransform * Vector3(localMax.x, localMin.y, localMin.z),
				worldTransform * Vector3(localMin.x, localMax.y, localMin.z),
				worldTransform * Vector3(localMax.x, localMax.y, localMin.z),
				worldTransform * Vector3(localMin.x, localMin.y, localMax.z),
				worldTransform * Vector3(localMax.x, localMin.y, localMax.z),
				worldTransform * Vector3(localMin.x, localMax.y, localMax.z),
				worldTransform * Vector3(localMax.x, localMax.y, localMax.z)
			};
			
			// Find the world space AABB that contains all transformed corners
			AABB worldBounds;
			worldBounds.min = corners[0];
			worldBounds.max = corners[0];
			for (int i = 1; i < 8; ++i)
			{
				worldBounds.min.x = std::min(worldBounds.min.x, corners[i].x);
				worldBounds.min.y = std::min(worldBounds.min.y, corners[i].y);
				worldBounds.min.z = std::min(worldBounds.min.z, corners[i].z);
				worldBounds.max.x = std::max(worldBounds.max.x, corners[i].x);
				worldBounds.max.y = std::max(worldBounds.max.y, corners[i].y);
				worldBounds.max.z = std::max(worldBounds.max.z, corners[i].z);
			}

			// Test capsule against transformed node AABB - skip if no intersection
			if (!capsule.GetBounds().Intersects(worldBounds))
			{
				continue;
			}

			if (node.numFaces > 0)
			{
				// Leaf node - test against triangles
				for (uint32 i = 0; i < node.numFaces; ++i)
				{
					const uint32 faceIndex = node.startFace + i;
					if (faceIndex * 3 + 2 >= indices.size())
					{
						continue;
					}

					// Get triangle vertices
					const uint32 i0 = indices[faceIndex * 3 + 0];
					const uint32 i1 = indices[faceIndex * 3 + 1];
					const uint32 i2 = indices[faceIndex * 3 + 2];

					if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
					{
						continue;
					}

					const auto localV0 = Vector3(vertices[i0].x, vertices[i0].y, vertices[i0].z);
					const auto localV1 = Vector3(vertices[i1].x, vertices[i1].y, vertices[i1].z);
					const auto localV2 = Vector3(vertices[i2].x, vertices[i2].y, vertices[i2].z);

					// Transform triangle vertices to world space
					const Vector3 worldV0 = worldTransform * localV0;
					const Vector3 worldV1 = worldTransform * localV1;
					const Vector3 worldV2 = worldTransform * localV2;

					// Test capsule against triangle
					Vector3 contactPoint, contactNormal;
					float penetrationDepth;
					float distance;

					if (CapsuleTriangleIntersection(capsule, worldV0, worldV1, worldV2, contactPoint, contactNormal, penetrationDepth, distance))
					{
						results.emplace_back(true, contactPoint, contactNormal, worldV0, worldV1, worldV2, penetrationDepth, distance);
						foundCollision = true;
					}
				}
			}
			else
			{
				// Internal node - add children to stack if they exist and we have space. The builder
				// always places children after their parent; a child index that does not move
				// forward is a malformed tree and would make this loop revisit nodes forever.
				if (stackCount < maxStackSize - 2 && node.children > current.nodeIndex && node.children + 1 < nodes.size())
				{
					stack[stackCount++] = { node.children };     // Left child
					stack[stackCount++] = { node.children + 1 }; // Right child
				}
			}
		}

		return foundCollision;
	}

	bool Entity::TestRayCollision(const Ray& ray, CollisionResult& result) const
	{
		ASSERT(IsCollidable());

		const auto& collisionTree = m_mesh->GetCollisionTree();
		if (collisionTree.IsEmpty())
		{
			return false;
		}

		// Transform ray from world space to local space
		const Matrix4 worldTransform = GetParentNodeFullTransform();
		const Matrix4 invWorldTransform = worldTransform.Inverse();

		const Vector3 localOrigin = invWorldTransform * ray.origin;
		Vector3 localDirection = invWorldTransform * (ray.origin + ray.GetDirection()) - localOrigin;
		localDirection.Normalize();

		const Ray localRay(localOrigin, localOrigin + localDirection);

		// Use stack-based traversal for optimal performance
		struct StackEntry
		{
			uint32 nodeIndex;
		};

		constexpr int maxStackSize = 64;
		StackEntry stack[maxStackSize];
		int stackCount = 1;
		stack[0] = { 0 }; // Start with root node

		bool foundCollision = false;
		float closestDistance = std::numeric_limits<float>::max();
		Vector3 closestContactPoint;
		Vector3 closestContactNormal;
		int32 closestFaceIndex = -1;

		const auto& nodes = collisionTree.GetNodes();
		const auto& vertices = collisionTree.GetVertices();
		const auto& indices = collisionTree.GetIndices();

		while (stackCount > 0 && stackCount < maxStackSize)
		{
			// Pop node from stack
			const StackEntry current = stack[--stackCount];

			if (current.nodeIndex >= nodes.size())
			{
				continue;
			}

			const auto& node = nodes[current.nodeIndex];

			// Test ray against node AABB in local space
			auto [intersects, distance] = localRay.IntersectsAABB(node.bounds);
			if (!intersects || distance > closestDistance)
			{
				continue;
			}

			if (node.numFaces > 0)
			{
				// Leaf node - test against triangles
				for (uint32 i = 0; i < node.numFaces; ++i)
				{
					const uint32 faceIndex = node.startFace + i;
					if (faceIndex * 3 + 2 >= indices.size())
					{
						continue;
					}

					// Get triangle vertices
					const uint32 i0 = indices[faceIndex * 3 + 0];
					const uint32 i1 = indices[faceIndex * 3 + 1];
					const uint32 i2 = indices[faceIndex * 3 + 2];

					if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
					{
						continue;
					}

					const auto v0 = Vector3(vertices[i0].x, vertices[i0].y, vertices[i0].z);
					const auto v1 = Vector3(vertices[i1].x, vertices[i1].y, vertices[i1].z);
					const auto v2 = Vector3(vertices[i2].x, vertices[i2].y, vertices[i2].z);

					// Test ray against triangle in local space
					auto [hitTriangle, hitDistance] = localRay.IntersectsTriangle(v0, v1, v2);

					if (hitTriangle && hitDistance < closestDistance)
					{
						closestDistance = hitDistance;
						closestFaceIndex = static_cast<int32>(faceIndex);

						// Calculate hit point in local space
						Vector3 localHitPoint = localRay.origin + localRay.GetDirection() * hitDistance;

						// Calculate triangle normal in local space
						Vector3 edge1 = v1 - v0;
						Vector3 edge2 = v2 - v0;
						Vector3 localNormal = edge1.Cross(edge2);
						localNormal.Normalize();

						// Transform hit point and normal to world space
						closestContactPoint = worldTransform * localHitPoint;
						closestContactNormal = worldTransform * localNormal - worldTransform * Vector3::Zero;
						closestContactNormal.Normalize();

						foundCollision = true;
					}
				}
			}
			else
			{
				// Internal node - add children to stack if they exist and we have space. The builder
				// always places children after their parent; a child index that does not move
				// forward is a malformed tree and would make this loop revisit nodes forever.
				if (stackCount < maxStackSize - 2 && node.children > current.nodeIndex && node.children + 1 < nodes.size())
				{
					stack[stackCount++] = { node.children };     // Left child
					stack[stackCount++] = { node.children + 1 }; // Right child
				}
			}
		}

		if (foundCollision)
		{
			result.hasCollision = true;
			result.contactPoint = closestContactPoint;
			result.contactNormal = closestContactNormal;
			result.penetrationDepth = closestDistance; // Distance along ray to hit point
			result.faceIndex = closestFaceIndex;
		}

		return foundCollision;
	}

	uint32 Entity::GetSurfaceTypeAt(const CollisionResult& hit) const
	{
		if (!m_mesh)
		{
			return 0;
		}

		// Map the hit face to its source submesh. Legacy collision trees have no mapping;
		// fall back to the first submesh so single-material meshes still resolve correctly.
		uint16 subMeshIndex = 0;
		const auto& faceSubMeshes = m_mesh->GetCollisionTree().GetFaceSubMeshes();
		if (hit.faceIndex >= 0 && static_cast<size_t>(hit.faceIndex) < faceSubMeshes.size())
		{
			subMeshIndex = faceSubMeshes[hit.faceIndex];
		}

		if (subMeshIndex >= GetNumSubEntities())
		{
			subMeshIndex = 0;
		}

		const SubEntity* subEntity = GetSubEntity(subMeshIndex);
		if (!subEntity)
		{
			return 0;
		}

		const MaterialPtr material = subEntity->GetMaterial();
		return material ? material->GetSurfaceTypeId() : 0;
	}
}
