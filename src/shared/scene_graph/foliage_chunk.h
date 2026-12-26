// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "foliage_layer.h"
#include "mesh_instance_data.h"
#include "renderable.h"
#include "movable_object.h"
#include "graphics/vertex_buffer.h"
#include "graphics/index_buffer.h"
#include "graphics/constant_buffer.h"
#include "math/aabb.h"
#include "math/matrix4.h"
#include "math/vector4.h"

#include <memory>
#include <vector>

namespace mmo
{
	class Foliage;
	class Camera;
	class GraphicsDevice;
	class RenderQueue;
	class FoliageLodGroup;

	/// @brief Per-instance transform data for a foliage instance.
	/// @details Foliage uses the engine-wide instance layout unchanged; see MeshInstanceData for what
	///          the layout is and why it is fixed. Kept as an alias so existing foliage and particle
	///          code keeps reading naturally.
	using FoliageInstanceData = MeshInstanceData;

	/// @brief A chunk of terrain that contains batched foliage instances.
	/// @details Each chunk manages a spatial region and renders all foliage instances
	///          within that region using GPU instancing for efficient rendering.
	class FoliageChunk final
		: public MovableObject
		, public Renderable
	{
	public:
		/// @brief Creates a new foliage chunk.
		/// @param parent The parent foliage system.
		/// @param layer The foliage layer this chunk renders.
		/// @param chunkX X coordinate of the chunk in chunk space.
		/// @param chunkZ Z coordinate of the chunk in chunk space.
		/// @param chunkSize Size of the chunk in world units.
		FoliageChunk(
			Foliage& parent,
			const FoliageLayerPtr& layer,
			int32 chunkX,
			int32 chunkZ,
			float chunkSize);

		/// @brief Creates a new foliage chunk that is not owned by a procedural Foliage system.
		/// @details Used by the authored (instanced) foliage system, which feeds explicit
		///          instances rather than generating them procedurally.
		/// @param layer The foliage layer this chunk renders.
		/// @param chunkX X coordinate of the chunk in chunk space.
		/// @param chunkZ Z coordinate of the chunk in chunk space.
		/// @param chunkSize Size of the chunk in world units.
		FoliageChunk(
			const FoliageLayerPtr& layer,
			int32 chunkX,
			int32 chunkZ,
			float chunkSize);

		~FoliageChunk() override = default;

	public:
		/// @brief Gets the X coordinate of this chunk.
		[[nodiscard]] int32 GetChunkX() const
		{
			return m_chunkX;
		}

		/// @brief Gets the Z coordinate of this chunk.
		[[nodiscard]] int32 GetChunkZ() const
		{
			return m_chunkZ;
		}

		/// @brief Gets the world position of the chunk's center.
		[[nodiscard]] Vector3 GetChunkCenter() const;

		/// @brief Gets the number of instances in this chunk.
		[[nodiscard]] size_t GetInstanceCount() const
		{
			return m_instances.size();
		}

		/// @brief Gets whether this chunk has any instances to render.
		[[nodiscard]] bool HasInstances() const
		{
			return !m_instances.empty();
		}

		/// @brief Clears all instances from this chunk.
		void ClearInstances();

		/// @brief Adds a foliage instance to this chunk.
		/// @param instanceData The instance transform data to add.
		void AddInstance(const FoliageInstanceData& instanceData);

		/// @brief Makes this chunk one detail level of its instances: it draws only those the group lists for it.
		/// @param group Decides which instance is drawn with which level. Counts the instances in the order
		///        they were added here. Null draws all of them.
		/// @param level The level this chunk's mesh stands for.
		void SetLodGroup(std::shared_ptr<const FoliageLodGroup> group, uint8 level);

		/// @brief Gets the bounding spheres (centre and radius) of all instances, available after BuildBuffers.
		[[nodiscard]] const std::vector<Vector4>& GetInstanceSpheres() const { return m_instanceSpheres; }

		/// @brief Builds GPU buffers from the current instance data.
		/// @param device The graphics device to create buffers with.
		void BuildBuffers(GraphicsDevice& device);

		/// @brief Updates the bounding box based on current instances.
		void UpdateBounds();

		/// @brief Checks if buffers need to be rebuilt.
		[[nodiscard]] bool NeedsRebuild() const
		{
			return m_needsRebuild;
		}

		/// @brief Marks this chunk as needing a buffer rebuild.
		void MarkNeedsRebuild()
		{
			m_needsRebuild = true;
		}

		/// @brief Gets the parent foliage system, or nullptr for authored (instanced) chunks.
		[[nodiscard]] Foliage* GetParent() const
		{
			return m_parent;
		}

		/// @brief Gets the foliage layer this chunk uses.
		[[nodiscard]] const FoliageLayerPtr& GetLayer() const
		{
			return m_layer;
		}

	public:
		// MovableObject interface
		
		/// @copydoc MovableObject::GetMovableType
		[[nodiscard]] const String& GetMovableType() const override;

		/// @copydoc MovableObject::GetBoundingBox
		[[nodiscard]] const AABB& GetBoundingBox() const override;

		/// @copydoc MovableObject::GetBoundingRadius
		[[nodiscard]] float GetBoundingRadius() const override;

		/// @brief The biggest plant counts, not the cell with all of them.
		[[nodiscard]] float GetShadowCasterRadius() const override { return m_largestInstanceExtent; }

		/// @copydoc MovableObject::VisitRenderables
		void VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables) override;

		/// @copydoc MovableObject::PopulateRenderQueue
		void PopulateRenderQueue(RenderQueue& queue) override;

		/// @copydoc MovableObject::SetCurrentCamera
		void SetCurrentCamera(Camera& cam) override;

		/// @brief Enables or disables per-instance frustum culling for every foliage chunk.
		/// @remark On by default. A chunk covers a large cell, so without this every pass that
		///         touches the cell (including the small near shadow cascades) draws all of its
		///         instances. The switch exists for A/B measurements.
		static void SetPerInstanceCullingEnabled(bool enabled) { s_perInstanceCulling = enabled; }

		/// @brief Returns whether per-instance frustum culling is enabled.
		[[nodiscard]] static bool IsPerInstanceCullingEnabled() { return s_perInstanceCulling; }

	public:
		// Renderable interface

		/// @copydoc Renderable::PrepareRenderOperation
		void PrepareRenderOperation(RenderOperation& operation) override;

		/// @copydoc Renderable::GetWorldTransform
		[[nodiscard]] const Matrix4& GetWorldTransform() const override;

		/// @copydoc Renderable::GetSquaredViewDepth
		[[nodiscard]] float GetSquaredViewDepth(const Camera& camera) const override;

		/// @brief Whether both the layer and the material cast shadows. A plant can leave its shadow to some of its
		///        parts this way, for example to a simple canopy instead of every stalk below it.
		[[nodiscard]] bool GetCastsShadows() const override;

		/// @brief Procedural ground cover stays out of the depth pre-pass: its materials' depth and
		///        G-Buffer alpha tests have been seen to disagree, and grass gains little from it.
		[[nodiscard]] bool IsExcludedFromDepthPrepass() const override { return m_parent != nullptr; }

		/// @copydoc Renderable::GetMaterial
		[[nodiscard]] MaterialPtr GetMaterial() const override;

		/// @copydoc Renderable::GetInstancingGeometry
		/// @remark Only authored chunks (trees), which place the same few meshes in every cell. Ground
		///         cover has one large instance list per cell already.
		[[nodiscard]] const void* GetInstancingGeometry() const override;

		/// @copydoc Renderable::AppendInstances
		void AppendInstances(std::vector<MeshInstanceData>& instances) const override;

		/// @copydoc Renderable::PrepareInstancedRenderOperation
		void PrepareInstancedRenderOperation(RenderOperation& operation) override;

	private:
		/// @brief Uploads the instances that survived culling, if this pass's draw still needs them.
		void UploadCulledInstances();

		/// @brief Writes the instances of m_visibleScratch, those in transition between two levels of detail with
		///        the share of their pixels this level shows.
		/// @param target Room for as many instances.
		void WriteVisibleInstances(MeshInstanceData* target) const;

		/// @brief Leaves out the instances that this chunk's material cannot draw in part and that show more of
		///        their other level of detail at the moment.
		void DropHalfFadedInstances();

		/// @brief Whether this chunk's material can show a share of an instance's pixels (see instance_coverage).
		[[nodiscard]] bool DrawsInPart() const;

	private:
		Foliage* m_parent;
		FoliageLayerPtr m_layer;
		int32 m_chunkX;
		int32 m_chunkZ;
		float m_chunkSize;
		AABB m_bounds;
		float m_boundingRadius = 0.0f;

		/// @brief Half the longest edge of the biggest instance's bounds (see GetShadowCasterRadius).
		float m_largestInstanceExtent = 0.0f;

		/// @brief Instance data for CPU-side storage.
		std::vector<FoliageInstanceData> m_instances;

		/// @brief World-space bounding sphere per instance (xyz = centre, w = radius), parallel to
		///        m_instances. Used for per-instance frustum culling.
		std::vector<Vector4> m_instanceSpheres;

		/// @brief GPU buffer containing instance transform matrices.
		VertexBufferPtr m_instanceBuffer;

		/// @brief Dynamic buffer receiving the instances that survived culling for the current pass.
		VertexBufferPtr m_culledInstanceBuffer;

		/// @brief Device the buffers were built with, for creating the culled buffer lazily.
		GraphicsDevice* m_device = nullptr;

		/// @brief Camera of the pass currently building its render queue (see SetCurrentCamera).
		Camera* m_cullCamera = nullptr;

		/// @brief Whether the next draw uses only the instances in m_visibleScratch.
		bool m_drawCulled = false;

		/// @brief Whether instances of the next draw show only a share of their pixels (see WriteVisibleInstances).
		bool m_drawFading = false;

		/// @brief Whether m_culledInstanceBuffer still has to receive the instances of m_visibleScratch.
		///        Uploading waits for the draw: a chunk merged into an instanced run never needs it.
		bool m_culledUploadPending = false;

		/// @brief Instance count of the next draw.
		uint32 m_drawInstanceCount = 0;

		/// @brief Indices of the instances that survived culling, reused between passes.
		std::vector<uint32> m_visibleScratch;

		/// @brief Instances of this level of detail without the dropped ones, reused between passes.
		std::vector<uint32> m_lodScratch;

		/// @brief Decides which instances are drawn with this chunk's level of detail. Null = all of them.
		std::shared_ptr<const FoliageLodGroup> m_lodGroup;

		/// @brief The level of detail this chunk's mesh stands for.
		uint8 m_lodLevel = 0;

		/// @brief Global per-instance culling switch.
		static bool s_perInstanceCulling;

		/// @brief Constant buffer for passing instance data to shaders.
		ConstantBufferPtr m_instanceConstantBuffer;

		/// @brief Whether buffers need to be rebuilt.
		bool m_needsRebuild = true;

		/// @brief Shared vertex data cloned from the mesh.
		std::unique_ptr<VertexData> m_vertexData;

		/// @brief Shared index data cloned from the mesh.
		std::unique_ptr<IndexData> m_indexData;

		/// @brief Static type name for MovableObject.
		static String s_movableType;

		/// @brief Type name of chunks that belong to InstancedFoliage (authored meshes like trees).
		static String s_instancedMovableType;
	};

	using FoliageChunkPtr = std::shared_ptr<FoliageChunk>;
}
