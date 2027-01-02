// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "renderable.h"
#include "render_queue.h"
#include "base/signal.h"
#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/sphere.h"

#include <memory>

namespace mmo
{
	struct Ray;
	struct Capsule;
	class RenderQueue;
	class MovableObjectFactory;
	class SceneNode;
	class Scene;
	class Camera;
	class Node;
	class OcclusionVolume;

	/// @brief Result of a collision test against collidable geometry
	struct CollisionResult
	{
		bool hasCollision = false;    ///< Whether collision was detected
		Vector3 contactPoint;         ///< Point where collision occurred
		Vector3 contactNormal;        ///< Surface normal at collision point
		Vector3 a, b, c;				/// Vertices of the triangle (if applicable)
		float penetrationDepth = 0.0f;///< How deep the capsule penetrates
		float distance;
		int32 faceIndex = -1;         ///< Index of the hit face in the collidable's collision tree (-1 = unknown)
	};

	/// @brief Interface for objects that can perform collision tests
	class ICollidable
	{
	public:
		/// @brief Virtual destructor
		virtual ~ICollidable() = default;

		/// @brief Test if a capsule collides with this object's geometry
		/// @param capsule The capsule to test (in world space)
		/// @param result Output collision information
		/// @return True if collision detected, false otherwise
		virtual bool TestCapsuleCollision(const Capsule& capsule, std::vector<CollisionResult>& results) const = 0;

		virtual bool TestRayCollision(const Ray& ray, CollisionResult& result) const = 0;

		/// @brief Check if this object supports collision testing
		/// @return True if collision testing is available
		virtual bool IsCollidable() const = 0;

		/// @brief Resolves the surface type id at a collision hit on this object.
		/// @param hit A collision result produced by this object's collision tests.
		/// @return The surface type id, or 0 if unknown.
		virtual uint32 GetSurfaceTypeAt(const CollisionResult& hit) const { return 0; }
	};

	/// Base class of an object in a scene which is movable, so it has a node which it is attached to.
	class MovableObject
	{
	public:
		signal<void(MovableObject&)> objectDestroyed;
		signal<void(MovableObject&)> objectAttached;
		signal<void(MovableObject&)> objectDetached;
		signal<void(MovableObject&)> objectMoved;

		/// Asked for every camera whether the object is to be rendered with it.
		using RenderingSignal = signal<bool(const MovableObject&, const Camera&), any_or<bool, true>>;

		/// Returns the signal that is raised before the object is rendered with a camera, also where the camera
		/// does not see it. It is created with the first call: nearly no object has listeners, and a look into an
		/// empty signal for each of ten thousand objects took a tenth of the frame.
		RenderingSignal& GetRenderingSignal();

		/// Whether somebody asked for the rendering signal.
		[[nodiscard]] bool HasRenderingSignal() const { return m_renderingSignal != nullptr; }

	private:
		std::unique_ptr<RenderingSignal> m_renderingSignal;

	protected:
		String m_name;
		MovableObjectFactory* m_creator;
		Scene* m_scene;
		Node* m_parentNode;
		bool m_parentIsTagPoint;
		bool m_visible;
		bool m_debugDisplay;
		float m_upperDistance;
		float m_squaredUpperDistance;
		float m_minPixelSize;
		bool m_beyondFarDistance;
		uint8 m_renderQueueId { Main };
		bool m_renderQueueIdSet { false };
		uint16 m_renderQueuePriority { 100 };
		bool m_renderQueuePrioritySet { false };
		uint32 m_queryFlags { 0xffffffff };
		uint32 m_visibilityFlags { 0xffffffff };
		mutable AABB m_worldAABB;
		mutable bool m_worldAABBDirty{ true };
		bool m_renderingDisabled;
		bool m_distanceFromBounds{ false };
		bool m_castShadows{ true };
		float m_opacity{ 1.0f };
		float m_cameraOpacity{ 1.0f };
		void* m_userObject{ nullptr };
		std::shared_ptr<OcclusionVolume> m_occlusionVolume;

		static uint32 m_defaultQueryFlags;
		static uint32 m_defaultVisibilityFlags;

	public:
		explicit MovableObject();
		explicit MovableObject(const String& name);
		virtual ~MovableObject();

	public:
		/// @brief Sets a user-defined object pointer for this movable.
		/// @param userObject Pointer to the user-defined object.
		void SetUserObject(void* userObject) { m_userObject = userObject; }

		/// @brief Gets the user-defined object pointer for this movable.
		/// @return The user-defined object pointer, cast to the specified type.
		template <typename T>
		T* GetUserObject() const { return static_cast<T*>(m_userObject); }

		virtual void SetCreator(MovableObjectFactory* creator) { m_creator = creator; }

		[[nodiscard]] virtual MovableObjectFactory* GetCreator() const { return m_creator; }

		virtual void SetScene(Scene* scene) { m_scene = scene; }
		
		[[nodiscard]] Scene* GetScene() const { return m_scene; }

		[[nodiscard]] virtual const String& GetName() const { return m_name; }

		[[nodiscard]] virtual const String& GetMovableType() const = 0;

		[[nodiscard]] virtual Node* GetParentNode() const;

		[[nodiscard]] virtual SceneNode* GetParentSceneNode() const;

		[[nodiscard]] virtual bool ParentIsTagPoint() const { return m_parentIsTagPoint; }

		virtual void NotifyAttachmentChanged(Node* parent, bool isTagPoint = false);

		virtual bool IsAttached() const;

		virtual void DetachFromParent();

		virtual bool IsInScene() const;

		virtual void NotifyMoved();

		virtual void SetCurrentCamera(Camera& cam);

		/// @brief Squared distance rendering distances are compared with, 0 without a parent node.
		/// @see SetRenderingDistanceFromBounds
		[[nodiscard]] float GetSquaredRenderingDepth(const Camera& cam) const;

		/// @brief Lifts the rendering-distance cull (SetRenderingDistance) decided by the last SetCurrentCamera.
		/// @remark Shadow cascades use this: their frustum bounds the casters, and a distance cut-off that moves
		///         with the camera made low-sun shadows and light shafts pop while walking.
		virtual void ClearRenderingDistanceCull() { m_beyondFarDistance = false; }

		[[nodiscard]] virtual const AABB& GetBoundingBox() const = 0;

		[[nodiscard]] virtual float GetBoundingRadius() const = 0;

		[[nodiscard]] virtual const AABB& GetWorldBoundingBox(bool derive = false) const;

		/// @brief Half the longest edge of the biggest single thing this object casts a shadow of. Shadow maps
		///        leave out what is smaller than their texels.
		/// @remark Read by worker threads, so it must not derive anything.
		[[nodiscard]] virtual float GetShadowCasterRadius() const;

		/// @brief Whether the next derive recomputes the world bounding box, which writes to the object. Until then
		///        worker threads must not ask for the box, see docs/threading.md.
		[[nodiscard]] bool HasOutdatedWorldBounds() const { return m_worldAABBDirty; }

		/// @brief Discards the cached world bounding box so the next derive recomputes it.
		///
		/// The world box is derived once and then cached, and for an object that never moves
		/// nothing else invalidates it. A subclass whose *local* bounds change in place -- terrain
		/// tiles rewriting their heights, for one -- has to say so here, or it keeps being culled
		/// against the box it had when it was first rendered. Call this rather than assigning to
		/// m_worldAABBDirty directly: a member of that name declared in a subclass silently shadows
		/// the base one, and the assignment then goes nowhere.
		void InvalidateWorldBounds() const
		{
			m_worldAABBDirty = true;
		}

		void SetRenderQueueGroup(uint8 queueId);

		void SetRenderQueueGroupAndPriority(uint8 queueId, uint16 priority);

		uint8 GetRenderQueueGroup() const;

		const Matrix4& GetParentNodeFullTransform() const;

		virtual void SetVisible(bool visible);

		[[nodiscard]] virtual bool ShouldBeVisible() const;

		[[nodiscard]] virtual bool IsVisible() const;

		virtual void SetRenderingDistance(const float dist)
		{
			m_upperDistance = dist;
			m_squaredUpperDistance = dist * dist;
		}

		[[nodiscard]] virtual float GetRenderingDistance() const { return m_upperDistance; }

		/// @brief Measures rendering distances from the object's world bounding box instead of its node.
		/// @remark For objects made of many placements (merged world model geometry), whose node says
		///         nothing about how close the nearest placement is.
		void SetRenderingDistanceFromBounds(const bool fromBounds) { m_distanceFromBounds = fromBounds; }

		/// @brief Whether distances are measured from the world bounding box. @see SetRenderingDistanceFromBounds
		[[nodiscard]] bool IsRenderingDistanceFromBounds() const { return m_distanceFromBounds; }

		virtual void SetRenderingMinPixelSize(const float pixelSize)
		{
			m_minPixelSize = pixelSize;
		}

		[[nodiscard]] virtual float GetRenderingMinPixelSize() const { return m_minPixelSize; }

		virtual void VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables = false) = 0;

		uint32 GetTypeFlags() const;

		uint32 GetQueryFlags() const { return m_queryFlags; }

		void SetQueryFlags(const uint32 mask) { m_queryFlags = mask; }
		
		virtual void SetDebugDisplayEnabled(const bool enabled) { m_debugDisplay = enabled; }

		[[nodiscard]] virtual bool IsDebugDisplayEnabled(void) const { return m_debugDisplay; }

		/// @brief Lets the object be left out of the view while everything in a volume is hidden behind something else.
		/// @param volume The volume it belongs to, or null (the default) if it is always drawn. See OcclusionCuller.
		void SetOcclusionVolume(std::shared_ptr<OcclusionVolume> volume) { m_occlusionVolume = std::move(volume); }

		/// @brief The volume the object belongs to, or null.
		[[nodiscard]] OcclusionVolume* GetOcclusionVolume() const { return m_occlusionVolume.get(); }

		/// @brief Whether the object can ever add something to the rendering queue. Nodes with nothing but objects that
		///        do not, like collision, are left out when the visible objects are collected.
		[[nodiscard]] virtual bool IsDrawn() const { return true; }

		/// @brief Method by which the movable must add Renderable instances to the rendering queue.
		virtual void PopulateRenderQueue(RenderQueue& queue) = 0;

		void SetCastShadows(bool enable) { m_castShadows = enable; }

		/// @remark Something that is mostly faded out casts none.
		[[nodiscard]] bool IsCastingShadows() const { return m_castShadows && m_opacity >= 0.5f; }

		/// @brief How much of the object is to be seen, to fade it in or out. Supported by entities only.
		/// @param opacity From 0 (not drawn at all) to 1 (the default).
		virtual void SetOpacity(const float opacity) { m_opacity = opacity; }

		[[nodiscard]] float GetOpacity() const { return m_opacity; }

		/// @brief Fades the object for the view only, because the camera is too close to it. Works on top of
		///        SetOpacity, but the object keeps its shadow. Supported by entities only.
		/// @param opacity From 0 (not drawn at all) to 1 (the default).
		virtual void SetCameraOpacity(const float opacity) { m_cameraOpacity = opacity; }

		[[nodiscard]] float GetCameraOpacity() const { return m_cameraOpacity; }

		/// @brief Get collidable interface if this object supports collision
		/// @return Pointer to collidable interface or nullptr if not supported
		virtual ICollidable* GetCollidable()
		{
			return nullptr;
		}

		/// @brief Get const collidable interface if this object supports collision
		/// @return Pointer to collidable interface or nullptr if not supported
		virtual const ICollidable* GetCollidable() const
		{
			return nullptr;
		}
	};
}
