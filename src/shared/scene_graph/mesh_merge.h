// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "mesh.h"
#include "world_model_merge.h"

#include "base/non_copyable.h"
#include "math/matrix4.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mmo
{
	class SubMesh;
	class VertexData;

	/// @brief Default vertex budget of one merged submesh; a bucket above it continues in the next part.
	constexpr size_t MaxMergedSubMeshVertices = 1000000;

	/// @brief Whether every component of a vector is finite (neither NaN nor infinite).
	[[nodiscard]] inline bool IsFiniteVector(const Vector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	/// @brief CPU copy of one submesh's geometry, read back from its GPU buffers.
	struct MeshMergeGeometry
	{
		std::vector<WorldModelMergeVertex> vertices;
		std::vector<uint32> indices;
	};

	/// @brief Merged geometry being collected for one material.
	struct MeshMergeBucket
	{
		/// @brief The material the merged submesh uses (may be null: the serializer then writes the default material).
		MaterialPtr material;
		std::vector<WorldModelMergeVertex> vertices;
		std::vector<uint32> indices;

		/// @brief Bounding radius of the largest placement in the bucket.
		float largestRadius = 0.0f;

		/// @brief Sum of the squared bounding radii of all placements in the bucket.
		float squaredRadiusSum = 0.0f;

		/// @brief Accounts for a placement in the radii.
		/// @param radius Bounding radius of the placement after its scale.
		void AddPlacementRadius(const float radius)
		{
			largestRadius = std::max(largestRadius, radius);
			squaredRadiusSum += radius * radius;
		}
	};

	/// @brief Tells up to which distance the merged submesh of a bucket is drawn
	///        (SubMesh::GetMaxViewDistance), 0 = always.
	using MeshMergeViewDistance = std::function<float(const MeshMergeBucket&)>;

	/// @brief Merge buckets by material name.
	using MeshMergeBuckets = std::map<String, MeshMergeBucket>;

	/// @brief Whether vertex data uses the standard static mesh layout (WorldModelMergeVertex in one
	///        buffer, at the offsets MeshDeserializer creates, without blend indices).
	[[nodiscard]] bool HasMergeableVertexLayout(const VertexData& vertexData);

	/// @brief Whether a mesh's geometry can be merged: no skeleton, and every submesh has index data
	///        and its own vertex data in the standard static mesh vertex layout.
	[[nodiscard]] bool CanMergeMesh(const Mesh& mesh);

	/// @brief Reads a submesh's vertices and indices back from its GPU buffers.
	/// @param subMesh A submesh with its own vertex data in the mergeable layout.
	/// @param out Receives the geometry; indices are widened to 32 bit.
	/// @return False when a buffer is missing or cannot be mapped.
	bool ReadSubMeshGeometry(const SubMesh& subMesh, MeshMergeGeometry& out);

	/// @brief Vertices up to which MergedGeometryPacker fills a vertex buffer. Small enough to create one between
	///        two frames.
	constexpr size_t MaxSharedBufferVertices = 128 * 1024;

	/// @brief Where a bucket's geometry lies in the buffers it shares with others.
	struct MergedGeometryRange
	{
		VertexBufferPtr vertexBuffer;
		IndexBufferPtr indexBuffer;
		uint32 vertexStart = 0;
		size_t indexStart = 0;
	};

	/// @brief Puts the geometry of buckets one after another into shared vertex and index buffers.
	/// @details What is next to each other in the same buffers, has the same material and the same transform is drawn
	///          in one call (see InstanceBatcher). So buckets have to be added sorted by material, and within a
	///          material in an order that keeps neighbours in the world together.
	class MergedGeometryPacker final : public NonCopyable
	{
	public:
		/// @param maxVertices Vertex budget of one buffer. A single bucket larger than it gets its own.
		explicit MergedGeometryPacker(size_t maxVertices = MaxSharedBufferVertices);

		/// @brief Adds a bucket, which must stay as it is until its buffers are created. Empty ones are left out.
		void Add(const MeshMergeBucket& bucket);

		/// @brief Creates the next pair of buffers.
		/// @return False if there was nothing left to create.
		bool CreateNextBuffers();

		/// @brief Whether all buffers are created.
		[[nodiscard]] bool IsDone() const { return m_next == m_buckets.size(); }

		/// @brief Finds a bucket's place. Null before its buffers are created.
		[[nodiscard]] const MergedGeometryRange* Find(const MeshMergeBucket& bucket) const;

	private:
		size_t m_maxVertices;
		std::vector<const MeshMergeBucket*> m_buckets;
		size_t m_next = 0;
		std::unordered_map<const MeshMergeBucket*, MergedGeometryRange> m_ranges;
	};

	/// @brief Creates a mesh with one submesh per non-empty bucket, in the static mesh vertex layout.
	/// @details Submeshes are named "m<index>" so their names are never empty. Index buffers are 16 bit
	///          when the vertices allow it. The bounds cover every vertex.
	/// @param name Name of the new (unmanaged) mesh.
	/// @param buckets The geometry by material. Left unchanged.
	/// @param viewDistance View distance of the submeshes; without it they are drawn as far as the mesh.
	/// @param packer Shared buffers that hold the buckets; a bucket it does not know gets buffers of its own.
	/// @return The mesh, or null when every bucket is empty.
	MeshPtr CreateMergedMesh(const String& name, MeshMergeBuckets& buckets, const MeshMergeViewDistance& viewDistance = {}, const MergedGeometryPacker* packer = nullptr);

	/// @brief Joins the solid parts of a merged mesh into at most two shadow parts (one-sided and two-sided).
	/// @details A shadow map needs only the positions, so parts that differ in nothing but the material need no
	///          draws of their own there: a richly decorated house has hundreds of them. Cut-out and translucent
	///          parts stay on their own.
	/// @param mesh The mesh CreateMergedMesh made from the buckets.
	/// @param buckets The same buckets.
	void AddShadowSubMeshes(Mesh& mesh, const MeshMergeBuckets& buckets);

	/// @brief Submesh geometry fetched once per distinct submesh, however often it is placed. It comes from the
	///        mesh's file where there is one, as reading buffers back waits for the graphics device.
	class MeshReadBackCache final
	{
	public:
		/// @brief Returns the geometry of a submesh, reading it back on first use.
		/// @param requireFinite When true, geometry with non-finite positions or indices out of range
		///        counts as unreadable. The check runs once, when the submesh is first read.
		/// @return Null when the submesh cannot be read back (or fails the check).
		const MeshMergeGeometry* Get(const Mesh& mesh, uint16 subMeshIndex, bool requireFinite = false);

		/// @brief Reads all submeshes of a mesh from its file, unless they are there already. Works on any thread,
		///        as it leaves the graphics device alone.
		/// @return False if the mesh has no file that fits it, so Get would have to read its buffers back.
		bool ReadFile(const Mesh& mesh);

		/// @brief Drops every cached copy.
		void Clear() { m_entries.clear(); }

	private:
		struct Entry
		{
			/// Null marks a submesh that could not be read, so it is not tried again.
			std::unique_ptr<MeshMergeGeometry> geometry;

			/// Every position is finite and every index refers to a vertex.
			bool finite = false;
		};

		/// @brief Checks the geometry and files it.
		const Entry& Store(const Mesh& mesh, uint16 subMeshIndex, std::unique_ptr<MeshMergeGeometry> geometry);

		std::map<std::pair<const Mesh*, uint16>, Entry> m_entries;
	};

	/// @brief Placements of one mesh at least this often are drawn instanced (one entity per placement
	///        sharing the loaded mesh) instead of being merged, so their geometry is not duplicated.
	constexpr size_t MinInstancedPlacements = 3;

	/// @brief Flags the placements whose key occurs at least minCount times.
	/// @param keys One key per placement: what makes two placements share one mesh (its path and
	///        material overrides).
	/// @param minCount The repeat count from which a placement counts as repeated.
	/// @return One flag per key; true where the key occurs at least minCount times.
	[[nodiscard]] std::vector<bool> FindRepeatedPlacements(const std::vector<String>& keys, size_t minCount = MinInstancedPlacements);

	/// @brief Merges placed meshes into buckets by material, split into parts that stay within a vertex
	///        budget per bucket.
	/// @details Part n holds the n-th piece of every material bucket: a material whose geometry exceeds
	///          the budget continues in the next part, so each part becomes one mesh.
	class MeshMergeAccumulator final
	{
	public:
		/// @param cache Read-back geometry, shared between accumulators that place the same meshes.
		/// @param maxVerticesPerBucket Vertex budget of one bucket. A single submesh larger than it
		///        still goes into one (otherwise empty) bucket.
		explicit MeshMergeAccumulator(MeshReadBackCache& cache, size_t maxVerticesPerBucket = MaxMergedSubMeshVertices);

		/// @brief Appends a mesh, transformed, to the buckets of its submeshes' materials.
		/// @param mesh A mergeable mesh (see CanMergeMesh).
		/// @param transform Mesh space to the merged space. Placements with a non-finite transform are refused.
		/// @param materialOverrides Material per submesh (by index); a missing or empty entry keeps the
		///        submesh's own material.
		/// @return False when the transform is not finite or a submesh could not be read back (submeshes
		///         merged before that stay merged).
		bool Add(const Mesh& mesh, const Matrix4& transform, const std::vector<String>& materialOverrides = {});

		/// @brief Like Add, with materials that are loaded already. Works on any thread if the cache has the mesh.
		/// @param materialOverrides Material per submesh (by index); a missing or null entry keeps the submesh's own.
		bool AddWithMaterials(const Mesh& mesh, const Matrix4& transform, const std::vector<MaterialPtr>& materialOverrides);

		/// @brief The merged parts.
		[[nodiscard]] std::vector<MeshMergeBuckets>& GetParts() { return m_parts; }

		/// @brief The merged parts.
		[[nodiscard]] const std::vector<MeshMergeBuckets>& GetParts() const { return m_parts; }

	private:
		MeshMergeBucket& BucketFor(const String& materialName, size_t vertexCount);

		MeshReadBackCache& m_cache;
		size_t m_maxVertices;
		std::vector<MeshMergeBuckets> m_parts;
	};
}
