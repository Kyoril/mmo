// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "mesh_merge.h"

#include "material_manager.h"
#include "mesh_serializer.h"
#include "sub_mesh.h"
#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "graphics/graphics_device.h"
#include "base/profiler.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace mmo
{
	namespace
	{
		/// Replaces a non-finite or degenerate direction with a unit fallback.
		void SanitizeDirection(Vector3& v, const Vector3& fallback)
		{
			if (!IsFiniteVector(v))
			{
				v = fallback;
				return;
			}

			const float length = v.GetLength();
			if (!std::isfinite(length) || length <= 1e-6f)
			{
				v = fallback;
			}
			else if (std::abs(length - 1.0f) > 1e-3f)
			{
				v /= length;
			}
		}

		/// Reads a mesh's geometry from its file. Fails for meshes that were made or changed in memory.
		bool ReadMeshFile(const Mesh& mesh, std::vector<MeshMergeGeometry>& out)
		{
			PROFILE_SCOPE("Mesh merge: ReadMeshFile");
			const String name{ mesh.GetName() };
			if (!AssetRegistry::HasFile(name))
			{
				return false;
			}

			const auto file = AssetRegistry::OpenFile(name);
			if (!file || !*file)
			{
				return false;
			}

			io::StreamSource source{ *file };
			io::Reader reader{ source };
			if (!ReadMeshGeometry(reader, out) || out.size() != mesh.GetSubMeshCount())
			{
				return false;
			}

			for (uint16 i = 0; i < mesh.GetSubMeshCount(); ++i)
			{
				const SubMesh& subMesh = mesh.GetSubMesh(i);
				if (!subMesh.vertexData || !subMesh.indexData || subMesh.vertexData->vertexCount != out[i].vertices.size() ||
					subMesh.indexData->indexCount != out[i].indices.size())
				{
					return false;
				}
			}

			return true;
		}
	}

	bool HasMergeableVertexLayout(const VertexData& vertexData)
	{
		if (!vertexData.vertexDeclaration || !vertexData.vertexBufferBinding ||
			vertexData.vertexBufferBinding->GetBufferCount() != 1 ||
			vertexData.vertexDeclaration->GetVertexSize(0) != sizeof(WorldModelMergeVertex))
		{
			return false;
		}

		// The offsets the static mesh loader uses (MeshDeserializer) - anything else is another layout
		const auto* decl = vertexData.vertexDeclaration;
		const auto offsetOf = [decl](const VertexElementSemantic semantic) -> int32
		{
			const VertexElement* element = decl->FindElementBySemantic(semantic);
			return element ? static_cast<int32>(element->GetOffset()) : -1;
		};

		return offsetOf(VertexElementSemantic::Position) == offsetof(WorldModelMergeVertex, pos) &&
			offsetOf(VertexElementSemantic::Diffuse) == offsetof(WorldModelMergeVertex, color) &&
			offsetOf(VertexElementSemantic::Normal) == offsetof(WorldModelMergeVertex, normal) &&
			offsetOf(VertexElementSemantic::Binormal) == offsetof(WorldModelMergeVertex, binormal) &&
			offsetOf(VertexElementSemantic::Tangent) == offsetof(WorldModelMergeVertex, tangent) &&
			offsetOf(VertexElementSemantic::TextureCoordinate) == offsetof(WorldModelMergeVertex, uv) &&
			!decl->FindElementBySemantic(VertexElementSemantic::BlendIndices);
	}

	bool CanMergeMesh(const Mesh& mesh)
	{
		if (mesh.HasSkeleton() || mesh.GetSubMeshCount() == 0)
		{
			return false;
		}

		for (uint16 i = 0; i < mesh.GetSubMeshCount(); ++i)
		{
			const SubMesh& subMesh = mesh.GetSubMesh(i);
			if (subMesh.useSharedVertices || !subMesh.vertexData || !subMesh.indexData || subMesh.indexData->indexCount == 0)
			{
				return false;
			}

			if (!HasMergeableVertexLayout(*subMesh.vertexData))
			{
				return false;
			}
		}

		return true;
	}

	bool ReadSubMeshGeometry(const SubMesh& subMesh, MeshMergeGeometry& out)
	{
		PROFILE_SCOPE("Mesh merge: ReadSubMesh (GPU readback)");
		if (!subMesh.vertexData || !subMesh.indexData || !subMesh.vertexData->vertexBufferBinding)
		{
			return false;
		}

		const VertexData& vertexData = *subMesh.vertexData;
		const IndexData& indexData = *subMesh.indexData;
		const VertexBufferPtr& vertexBuffer = vertexData.vertexBufferBinding->GetBuffer(0);
		if (!vertexBuffer || !indexData.indexBuffer)
		{
			return false;
		}

		const auto* vertexBytes = static_cast<const uint8*>(vertexBuffer->Map(LockOptions::ReadOnly));
		if (!vertexBytes)
		{
			return false;
		}

		out.vertices.resize(vertexData.vertexCount);
		std::memcpy(out.vertices.data(), vertexBytes + vertexData.vertexStart * sizeof(WorldModelMergeVertex),
			vertexData.vertexCount * sizeof(WorldModelMergeVertex));
		vertexBuffer->Unmap();

		const void* indexBytes = indexData.indexBuffer->Map(LockOptions::ReadOnly);
		if (!indexBytes)
		{
			return false;
		}

		out.indices.resize(indexData.indexCount);
		if (indexData.indexBuffer->GetIndexSize() == IndexBufferSize::Index_16)
		{
			const auto* indices = static_cast<const uint16*>(indexBytes) + indexData.indexStart;
			std::copy_n(indices, indexData.indexCount, out.indices.begin());
		}
		else
		{
			const auto* indices = static_cast<const uint32*>(indexBytes) + indexData.indexStart;
			std::copy_n(indices, indexData.indexCount, out.indices.begin());
		}
		indexData.indexBuffer->Unmap();

		return true;
	}

	MergedGeometryPacker::MergedGeometryPacker(const size_t maxVertices)
		: m_maxVertices(maxVertices)
	{
	}

	void MergedGeometryPacker::Add(const MeshMergeBucket& bucket)
	{
		if (!bucket.indices.empty())
		{
			m_buckets.push_back(&bucket);
		}
	}

	bool MergedGeometryPacker::CreateNextBuffers()
	{
		if (IsDone())
		{
			return false;
		}

		PROFILE_SCOPE("Mesh merge: CreateNextBuffers");

		const size_t begin = m_next;
		size_t vertexCount = 0;
		size_t indexCount = 0;
		while (m_next < m_buckets.size() && (m_next == begin || vertexCount + m_buckets[m_next]->vertices.size() <= m_maxVertices))
		{
			vertexCount += m_buckets[m_next]->vertices.size();
			indexCount += m_buckets[m_next]->indices.size();
			++m_next;
		}

		std::vector<WorldModelMergeVertex> vertices;
		vertices.reserve(vertexCount);
		std::vector<uint32> indices;
		indices.reserve(indexCount);
		for (size_t i = begin; i < m_next; ++i)
		{
			const MeshMergeBucket& bucket = *m_buckets[i];
			const uint32 vertexStart = static_cast<uint32>(vertices.size());

			MergedGeometryRange& range = m_ranges[&bucket];
			range.vertexStart = vertexStart;
			range.indexStart = indices.size();

			vertices.insert(vertices.end(), bucket.vertices.begin(), bucket.vertices.end());
			for (const uint32 index : bucket.indices)
			{
				indices.push_back(vertexStart + index);
			}
		}

		GraphicsDevice& device = GraphicsDevice::Get();
		const VertexBufferPtr vertexBuffer = device.CreateVertexBuffer(vertices.size(), sizeof(WorldModelMergeVertex), BufferUsage::StaticWriteOnly, vertices.data());
		const IndexBufferPtr indexBuffer = device.CreateIndexBuffer(indices.size(), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, indices.data());
		for (size_t i = begin; i < m_next; ++i)
		{
			MergedGeometryRange& range = m_ranges[m_buckets[i]];
			range.vertexBuffer = vertexBuffer;
			range.indexBuffer = indexBuffer;
		}

		return true;
	}

	const MergedGeometryRange* MergedGeometryPacker::Find(const MeshMergeBucket& bucket) const
	{
		const auto it = m_ranges.find(&bucket);
		return it != m_ranges.end() ? &it->second : nullptr;
	}

	MeshPtr CreateMergedMesh(const String& name, MeshMergeBuckets& buckets, const MeshMergeViewDistance& viewDistance, const MergedGeometryPacker* packer)
	{
		PROFILE_SCOPE("Mesh merge: CreateMergedMesh");
		if (buckets.empty())
		{
			return nullptr;
		}

		auto mesh = std::make_shared<Mesh>(name);
		// A null AABB is a zero box at the origin, and combining points with it keeps the origin inside:
		// the bounds start at the first vertex instead, or a merged group far from its world model's
		// origin would reach back to it and never be culled.
		AABB bounds;
		bool hasBounds = false;

		auto& device = GraphicsDevice::Get();
		for (auto& [materialName, bucket] : buckets)
		{
			if (bucket.indices.empty())
			{
				continue;
			}

			SubMesh& subMesh = mesh->CreateSubMesh("m" + std::to_string(mesh->GetSubMeshCount()));
			subMesh.useSharedVertices = false;
			subMesh.SetMaterial(bucket.material);
			if (viewDistance)
			{
				subMesh.SetMaxViewDistance(viewDistance(bucket));
			}

			const MergedGeometryRange* range = packer ? packer->Find(bucket) : nullptr;
			subMesh.SetSharingBuffers(range != nullptr);

			subMesh.vertexData = std::make_unique<VertexData>(&device);
			subMesh.vertexData->vertexCount = static_cast<uint32>(bucket.vertices.size());
			subMesh.vertexData->vertexStart = range ? range->vertexStart : 0;

			uint32 offset = 0;
			auto* decl = subMesh.vertexData->vertexDeclaration;
			offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Position).GetSize();
			offset += decl->AddElement(0, offset, VertexElementType::ColorArgb, VertexElementSemantic::Diffuse).GetSize();
			offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Normal).GetSize();
			offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Binormal).GetSize();
			offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Tangent).GetSize();
			decl->AddElement(0, offset, VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);

			subMesh.vertexData->vertexBufferBinding->SetBinding(0, range ? range->vertexBuffer : device.CreateVertexBuffer(
				static_cast<uint32>(bucket.vertices.size()), sizeof(WorldModelMergeVertex), BufferUsage::StaticWriteOnly, bucket.vertices.data()));

			subMesh.indexData = std::make_unique<IndexData>();
			subMesh.indexData->indexStart = range ? range->indexStart : 0;
			subMesh.indexData->indexCount = static_cast<uint32>(bucket.indices.size());
			if (range)
			{
				subMesh.indexData->indexBuffer = range->indexBuffer;
			}
			else if (bucket.vertices.size() <= 0xFFFF)
			{
				std::vector<uint16> narrow(bucket.indices.begin(), bucket.indices.end());
				subMesh.indexData->indexBuffer = device.CreateIndexBuffer(
					static_cast<uint32>(narrow.size()), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, narrow.data());
			}
			else
			{
				subMesh.indexData->indexBuffer = device.CreateIndexBuffer(
					static_cast<uint32>(bucket.indices.size()), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, bucket.indices.data());
			}

			for (const auto& vertex : bucket.vertices)
			{
				if (hasBounds)
				{
					bounds.Combine(vertex.pos);
				}
				else
				{
					bounds = AABB(vertex.pos, vertex.pos);
					hasBounds = true;
				}
			}
		}

		if (mesh->GetSubMeshCount() == 0)
		{
			return nullptr;
		}

		mesh->SetBounds(bounds);
		return mesh;
	}

	void AddShadowSubMeshes(Mesh& mesh, const MeshMergeBuckets& buckets)
	{
		PROFILE_SCOPE("Mesh merge: AddShadowSubMeshes");

		struct Joined
		{
			MaterialPtr material;
			std::vector<uint16> parts;
			size_t vertexCount = 0;
			size_t indexCount = 0;
			std::vector<const MeshMergeBucket*> buckets;
		};
		std::array<Joined, 2> joined;

		// CreateMergedMesh leaves out empty buckets
		uint16 part = 0;
		for (const auto& [materialName, bucket] : buckets)
		{
			if (bucket.indices.empty())
			{
				continue;
			}

			const uint16 index = part++;
			const MaterialPtr& material = bucket.material;
			if (!material || material->GetType() == MaterialType::Masked || material->IsTranslucent() || material->IsWireframe())
			{
				continue;
			}

			Joined& target = joined[material->IsTwoSided() ? 1 : 0];
			if (!target.material)
			{
				target.material = material;
			}
			target.parts.push_back(index);
			target.buckets.push_back(&bucket);
			target.vertexCount += bucket.vertices.size();
			target.indexCount += bucket.indices.size();
		}

		auto& device = GraphicsDevice::Get();
		for (const Joined& source : joined)
		{
			if (source.parts.size() < 2)
			{
				continue;
			}

			std::vector<Vector3> positions;
			positions.reserve(source.vertexCount);
			std::vector<uint32> indices;
			indices.reserve(source.indexCount);
			for (const MeshMergeBucket* bucket : source.buckets)
			{
				const uint32 first = static_cast<uint32>(positions.size());
				for (const WorldModelMergeVertex& vertex : bucket->vertices)
				{
					positions.push_back(vertex.pos);
				}
				for (const uint32 index : bucket->indices)
				{
					indices.push_back(first + index);
				}
			}

			SubMesh& subMesh = mesh.CreateShadowSubMesh();
			subMesh.SetMaterial(source.material);

			// The vertex shaders of materials ask for the full vertex. Nothing reads what they make of the rest
			// while only depth is written, so it aliases the position instead of taking up memory.
			subMesh.vertexData = std::make_unique<VertexData>(&device);
			subMesh.vertexData->vertexCount = static_cast<uint32>(positions.size());
			subMesh.vertexData->vertexStart = 0;
			auto* decl = subMesh.vertexData->vertexDeclaration;
			decl->AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Position);
			decl->AddElement(0, 0, VertexElementType::ColorArgb, VertexElementSemantic::Diffuse);
			decl->AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Normal);
			decl->AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Binormal);
			decl->AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Tangent);
			decl->AddElement(0, 0, VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);
			subMesh.vertexData->vertexBufferBinding->SetBinding(0, device.CreateVertexBuffer(
				static_cast<uint32>(positions.size()), sizeof(Vector3), BufferUsage::StaticWriteOnly, positions.data()));

			subMesh.indexData = std::make_unique<IndexData>();
			subMesh.indexData->indexStart = 0;
			subMesh.indexData->indexCount = static_cast<uint32>(indices.size());
			subMesh.indexData->indexBuffer = device.CreateIndexBuffer(
				static_cast<uint32>(indices.size()), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, indices.data());

			for (const uint16 index : source.parts)
			{
				mesh.GetSubMesh(index).SetInShadowSubMesh(true);
			}
		}
	}

	std::vector<bool> FindRepeatedPlacements(const std::vector<String>& keys, const size_t minCount)
	{
		std::map<String, size_t> counts;
		for (const String& key : keys)
		{
			++counts[key];
		}

		std::vector<bool> repeated(keys.size(), false);
		for (size_t i = 0; i < keys.size(); ++i)
		{
			repeated[i] = counts[keys[i]] >= minCount;
		}

		return repeated;
	}

	const MeshMergeGeometry* MeshReadBackCache::Get(const Mesh& mesh, const uint16 subMeshIndex, const bool requireFinite)
	{
		const auto key = std::make_pair(&mesh, subMeshIndex);
		auto it = m_entries.find(key);
		if (it == m_entries.end() && ReadFile(mesh))
		{
			it = m_entries.find(key);
		}

		if (it == m_entries.end())
		{
			auto geometry = std::make_unique<MeshMergeGeometry>();
			if (subMeshIndex >= mesh.GetSubMeshCount() || !ReadSubMeshGeometry(mesh.GetSubMesh(subMeshIndex), *geometry))
			{
				geometry.reset();
			}
			Store(mesh, subMeshIndex, std::move(geometry));
			it = m_entries.find(key);
		}

		if (requireFinite && !it->second.finite)
		{
			return nullptr;
		}

		return it->second.geometry.get();
	}

	bool MeshReadBackCache::ReadFile(const Mesh& mesh)
	{
		if (m_entries.contains(std::make_pair(&mesh, static_cast<uint16>(0))))
		{
			return true;
		}

		std::vector<MeshMergeGeometry> fileGeometry;
		if (!ReadMeshFile(mesh, fileGeometry))
		{
			return false;
		}

		for (uint16 i = 0; i < fileGeometry.size(); ++i)
		{
			Store(mesh, i, std::make_unique<MeshMergeGeometry>(std::move(fileGeometry[i])));
		}

		return !fileGeometry.empty();
	}

	const MeshReadBackCache::Entry& MeshReadBackCache::Store(const Mesh& mesh, const uint16 subMeshIndex, std::unique_ptr<MeshMergeGeometry> geometry)
	{
		Entry& entry = m_entries[std::make_pair(&mesh, subMeshIndex)];
		entry.geometry = std::move(geometry);

		// Validated once here rather than per placement
		entry.finite = entry.geometry &&
			std::all_of(entry.geometry->vertices.begin(), entry.geometry->vertices.end(), [](const WorldModelMergeVertex& v) { return IsFiniteVector(v.pos); }) &&
			std::none_of(entry.geometry->indices.begin(), entry.geometry->indices.end(), [&entry](const uint32 index) { return index >= entry.geometry->vertices.size(); });
		return entry;
	}

	MeshMergeAccumulator::MeshMergeAccumulator(MeshReadBackCache& cache, const size_t maxVerticesPerBucket)
		: m_cache(cache)
		, m_maxVertices(std::max<size_t>(1, maxVerticesPerBucket))
	{
	}

	bool MeshMergeAccumulator::Add(const Mesh& mesh, const Matrix4& transform, const std::vector<String>& materialOverrides)
	{
		std::vector<MaterialPtr> materials(materialOverrides.size());
		for (size_t i = 0; i < materials.size(); ++i)
		{
			if (materialOverrides[i].empty())
			{
				continue;
			}

			materials[i] = MaterialManager::Get().Load(materialOverrides[i]);
			if (!materials[i])
			{
				WLOG("Mesh merge: material override " << materialOverrides[i] << " of " << mesh.GetName()
					<< " submesh " << i << " did not load, using the submesh's own material");
			}
		}

		return AddWithMaterials(mesh, transform, materials);
	}

	bool MeshMergeAccumulator::AddWithMaterials(const Mesh& mesh, const Matrix4& transform, const std::vector<MaterialPtr>& materialOverrides)
	{
		if (!transform.IsFinite())
		{
			return false;
		}

		const Vector3 axisX(transform[0][0], transform[1][0], transform[2][0]);
		const Vector3 axisY(transform[0][1], transform[1][1], transform[2][1]);
		const Vector3 axisZ(transform[0][2], transform[1][2], transform[2][2]);
		const float radius = mesh.GetBoundRadius() * std::max({ axisX.GetLength(), axisY.GetLength(), axisZ.GetLength() });

		bool complete = true;
		for (uint16 subIndex = 0; subIndex < mesh.GetSubMeshCount(); ++subIndex)
		{
			// Source data can hold anything: unreadable geometry, positions that are not finite and
			// indices out of range cannot be repaired, so such a submesh is left out.
			const MeshMergeGeometry* geometry = m_cache.Get(mesh, subIndex, true);
			if (!geometry)
			{
				complete = false;
				continue;
			}

			const SubMesh& subMesh = mesh.GetSubMesh(subIndex);
			MaterialPtr material = subIndex < materialOverrides.size() ? materialOverrides[subIndex] : nullptr;
			if (!material)
			{
				material = subMesh.GetMaterial();
			}

			const String materialName = material ? String(material->GetName()) : String();
			MeshMergeBucket& bucket = BucketFor(materialName, geometry->vertices.size());
			bucket.material = material;
			bucket.AddPlacementRadius(radius);

			const size_t first = bucket.vertices.size();
			const size_t firstIndex = bucket.indices.size();
			AppendTransformedGeometry(geometry->vertices.data(), geometry->vertices.size(),
				geometry->indices.data(), geometry->indices.size(), transform, bucket.vertices, bucket.indices);

			// A finite transform of finite positions can still overflow; such a placement is undone.
			if (!std::all_of(bucket.vertices.begin() + static_cast<std::ptrdiff_t>(first), bucket.vertices.end(),
				[](const WorldModelMergeVertex& v) { return IsFiniteVector(v.pos); }))
			{
				bucket.vertices.resize(first);
				bucket.indices.resize(firstIndex);
				complete = false;
				continue;
			}

			for (size_t i = first; i < bucket.vertices.size(); ++i)
			{
				WorldModelMergeVertex& v = bucket.vertices[i];
				SanitizeDirection(v.normal, Vector3::UnitY);
				SanitizeDirection(v.tangent, Vector3::UnitX);
				SanitizeDirection(v.binormal, Vector3::UnitZ);
				for (float& uv : v.uv)
				{
					if (!std::isfinite(uv))
					{
						uv = 0.0f;
					}
				}
			}
		}

		return complete;
	}

	MeshMergeBucket& MeshMergeAccumulator::BucketFor(const String& materialName, const size_t vertexCount)
	{
		for (auto& part : m_parts)
		{
			auto it = part.find(materialName);
			if (it == part.end())
			{
				return part[materialName];
			}

			if (it->second.vertices.empty() || it->second.vertices.size() + vertexCount <= m_maxVertices)
			{
				return it->second;
			}
		}

		return m_parts.emplace_back()[materialName];
	}
}
