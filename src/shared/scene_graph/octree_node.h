#pragma once

#include "scene_node.h"

namespace mmo
{
	class Octree;

	class OctreeNode final : public SceneNode
	{
	public:
		OctreeNode(Scene& creator);

		OctreeNode(Scene& creator, const std::string& name);

		~OctreeNode() override;

	public:

		Node* RemoveChild(uint32 index) override;

		Node* RemoveChild(const String& name) override;

		Node* RemoveChild(Node& child) override;

		void RemoveAllChildren() override;

		Octree* GetOctant() const { return m_octant; }

		void SetOctant(Octree* octant) { m_octant = octant; }

		bool IsInAABB(const AABB& aabb) const;

		AABB& GetLocalAABB() { return m_localBounds; }

		/// @brief Whether any attached object can be drawn. @see MovableObject::IsDrawn
		[[nodiscard]] bool HasDrawnObjects() const { return m_hasDrawnObjects; }

		/// @brief Queues the attached objects that the camera sees.
		/// @param camera The camera.
		/// @param renderQueue The queue.
		/// @param onlyShadowCasters Whether to leave out what casts no shadow.
		/// @param isInside Whether the node's bounds are completely in the camera's frustum.
		void AddToRenderQueue(Camera& camera, RenderQueue& renderQueue, bool onlyShadowCasters, bool isInside);

	protected:

		void UpdateBounds() override;

		void RemoveNodeAndChildren();

	protected:
		AABB m_localBounds {};

		Octree* m_octant { nullptr };

		bool m_hasDrawnObjects { false };
	};
}
