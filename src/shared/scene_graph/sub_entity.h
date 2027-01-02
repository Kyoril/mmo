// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "sub_mesh.h"
#include "scene_graph/renderable.h"

namespace mmo
{
	class Entity;
	class SubMesh;

	/// @brief A sub entity of an Entity which represents a certain part.
	class SubEntity : public Renderable
	{
	public:
		SubEntity(Entity& parent, SubMesh& subMesh);

	public:
		/// @brief Gets the parent entity that this sub entity belongs to.
		[[nodiscard]] Entity& GetParent() const { return m_parent; }

		/// @brief Gets the sub mesh assigned to this sub entity.
		[[nodiscard]] SubMesh& GetSubMesh() const { return m_subMesh; }
		
		/// @copydoc Renderable::PrepareRenderOperation
		virtual void PrepareRenderOperation(RenderOperation& operation) override;

		/// @copydoc Renderable::GetSquaredViewDepth
		/// @remark Measured to the middle of the bounds for merged world model parts, whose node is the origin of the
		///         whole model.
		[[nodiscard]] float GetSquaredViewDepth(const Camera& camera) const override;
		
		/// @copydoc Renderable::GetWorldTransform
		const Matrix4& GetWorldTransform() const override;

		/// @copydoc Renderable::GetMaterial
		[[nodiscard]] MaterialPtr GetMaterial() const override { return GetMaterialRef(); }

		/// @brief The same material without counting another reference, for code that runs for every part in view.
		[[nodiscard]] const MaterialPtr& GetMaterialRef() const { return m_material ? m_material : static_cast<const SubMesh&>(m_subMesh).GetMaterial(); }

		/// @copydoc Renderable::GetCastsShadows
		/// @remark Forwards to the owning Entity: shadow casting is a property of the whole object,
		///         and the Entity is what the shadow-caster gather filters on.
		[[nodiscard]] bool GetCastsShadows() const override;

		/// @copydoc Renderable::IsExcludedFromDepthPrepass
		/// @remark Skinned entities are left out as well: a figure consists of a dozen parts that each cost a
		///         draw of their own, and it hides far too few pixels to win that back. So are the far parts and the
		///         clutter of world models, see Scene::SetDepthPrepassDistance.
		[[nodiscard]] bool IsExcludedFromDepthPrepass() const override;

		/// @copydoc Renderable::GetOpacity
		[[nodiscard]] float GetOpacity() const override;

		/// @copydoc Renderable::GetInstancingGeometry
		/// @remark Skinned entities need their own bone matrices and translucent ones keep their order,
		///         so both are always drawn on their own.
		[[nodiscard]] const void* GetInstancingGeometry() const override;

		/// @copydoc Renderable::GetJoinableIndices
		[[nodiscard]] const IndexData* GetJoinableIndices() const override;

		/// @copydoc Renderable::AppendInstances
		void AppendInstances(std::vector<MeshInstanceData>& instances) const override;

		/// @brief Sets the material to use when rendering this renderable.
		/// @param material The material to use for rendering or nullptr to use a default material.
		void SetMaterial(const MaterialPtr& material) { m_material = material; }

		void SetVisible(bool visible) { m_visible = visible; }

		[[nodiscard]] bool IsVisible() const { return m_visible; }

	private:
		Entity& m_parent;
		SubMesh& m_subMesh;
		bool m_visible { true };

		uint8 m_renderQueueId { 0 };
		bool m_renderQueueIdSet { false };
		uint16 m_renderQueuePriority { 0 };
		bool m_renderQueuePrioritySet { false };

		MaterialPtr m_material;
	};
}
