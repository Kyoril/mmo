// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <set>
#include <utility>
#include <vector>

#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "graphics/vertex_buffer.h"
#include "graphics/index_buffer.h"
#include "graphics/vertex_index_data.h"

namespace mmo
{
	struct VertexBoneAssignment;
	class RenderOperation;
	class Mesh;

	/// @brief This class is a renderable part of a mesh with it's own material id.
	class SubMesh
	{
	public:
		/// @brief Creates a new instance of the SubMesh class and initializes it.
		/// @param parent The Mesh parent that this sub mesh belongs to.
		SubMesh(Mesh& parent);

	public:
		/// @brief Prepares a render operation in order to be able to render the sub mesh.
		/// @param op The render operation to setup.
		void PrepareRenderOperation(RenderOperation& op) const;

		/// @brief Gets the material assigned to this sub mesh.
		[[nodiscard]] MaterialPtr& GetMaterial() { return m_material; }

		/// @brief Gets the material assigned to this sub mesh.
		[[nodiscard]] const MaterialPtr& GetMaterial() const { return m_material; }

		void SetMaterialName(const String& name);

		/// @brief Sets the material used by this sub mesh.
		/// @param material The new material to use or nullptr if no material should be used.
		void SetMaterial(const MaterialPtr& material);

		void AddBoneAssignment(const VertexBoneAssignment& vertBoneAssign);

		void ClearBoneAssignments();

		typedef std::vector<std::pair<size_t, VertexBoneAssignment>> VertexBoneAssignmentList;
		const VertexBoneAssignmentList& GetBoneAssignments() const { return m_boneAssignments; }

		void CompileBoneAssignments();

		void SetTopologyType(TopologyType type) { m_topologyType = type; }

		bool BoneAssignmentsOutOfDate() const { return m_boneAssignmentsOutOfDate; }

		bool HasTag(const String& tag) const;

		void AddTag(const String& tag);

		void RemoveTag(const String& tag);

		void ClearTags();

		bool HasTags() const { return !m_tags.empty(); }

		uint16 TagCount() const { return static_cast<uint16>(m_tags.size()); }

		const String& GetTag(uint16 index) const;

		bool IsVisibleByDefault() const { return m_visibleByDefault; }

		void SetVisibleByDefault(bool visible) { m_visibleByDefault = visible; }

		/// @brief Distance up to which this part of a mesh is drawn, 0 = as far as the whole mesh.
		/// @remark Set on merged geometry, where a part holds every placement of one material and is not
		///         worth a draw once its largest one is tiny on screen. Not saved with the mesh.
		[[nodiscard]] float GetMaxViewDistance() const { return m_maxViewDistance; }

		/// @brief Sets the distance up to which this part is drawn. @see GetMaxViewDistance
		void SetMaxViewDistance(const float distance) { m_maxViewDistance = distance; }

		/// @brief Whether the mesh's shadow parts (Mesh::GetShadowSubMeshes) hold the triangles of this part.
		[[nodiscard]] bool IsInShadowSubMesh() const { return m_inShadowSubMesh; }

		/// @brief Sets whether the mesh's shadow parts hold the triangles of this part.
		void SetInShadowSubMesh(const bool value) { m_inShadowSubMesh = value; }

		/// @brief Whether the vertices and indices are a part of buffers that other parts use as well.
		/// @details The indices count from the start of the vertex buffer, so neighbours in the index buffer can be
		///          drawn in one call. See MergedGeometryPacker.
		[[nodiscard]] bool IsSharingBuffers() const { return m_sharingBuffers; }

		/// @brief Sets whether the vertices and indices are a part of shared buffers.
		void SetSharingBuffers(const bool value) { m_sharingBuffers = value; }

	public:
		Mesh& parent;

		std::unique_ptr<VertexData> vertexData{nullptr};
		std::unique_ptr<IndexData> indexData{nullptr};

		typedef std::vector<uint16> IndexMap;
		IndexMap blendIndexToBoneIndexMap{};

		MaterialPtr m_material { nullptr };
		bool useSharedVertices { true };

	private:
		bool m_boneAssignmentsOutOfDate { false };
		TopologyType m_topologyType = TopologyType::TriangleList;
		VertexBoneAssignmentList m_boneAssignments {};
		std::set<String> m_tags;
		bool m_visibleByDefault = true;
		float m_maxViewDistance = 0.0f;
		bool m_inShadowSubMesh = false;
		bool m_sharingBuffers = false;
	};
}
