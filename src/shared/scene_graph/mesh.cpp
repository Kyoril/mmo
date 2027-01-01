// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "mesh.h"
#include "graphics/graphics_device.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <ranges>

#include "skeleton_mgr.h"
#include "skinned_shadow_geometry.h"
#include "graphics/vertex_index_data.h"
#include "log/default_log_levels.h"


namespace mmo
{
	Mesh::Mesh(String name)
		: m_name(std::move(name))
	{
	}

	Mesh::~Mesh() = default;

	void Mesh::SetSkinnedShadowGeometry(std::unique_ptr<SkinnedShadowGeometry> geometry)
	{
		m_skinnedShadowGeometry = std::move(geometry);
	}

	SubMesh & Mesh::CreateSubMesh()
	{
		m_skinnedShadowGeometry.reset();

		auto subMesh = std::make_unique<SubMesh>(*this);
		m_subMeshes.emplace_back(std::move(subMesh));

		return *m_subMeshes.back();
	}

	SubMesh& Mesh::CreateShadowSubMesh()
	{
		SubMesh& subMesh = *m_shadowSubMeshes.emplace_back(std::make_unique<SubMesh>(*this));
		subMesh.useSharedVertices = false;
		return subMesh;
	}

	SubMesh & Mesh::CreateSubMesh(const std::string & name)
	{
		auto& mesh = CreateSubMesh();
		NameSubMesh(m_subMeshes.size() - 1, name);

		return mesh;
	}

	void Mesh::NameSubMesh(const uint16 index, const std::string & name)
	{
		// Remove existing submesh name for this index
		for (auto it = m_subMeshNames.begin(); it != m_subMeshNames.end(); ++it)
		{
			if (it->second == index)
			{
				m_subMeshNames.erase(it);
				break;
			}
		}

		m_subMeshNames[name] = index;
	}

	bool Mesh::GetSubMeshName(const uint16 index, String& name) const
	{
		for (const auto& [subMeshName, subMeshIndex] : m_subMeshNames)
		{
			if (subMeshIndex == index)
			{
				name = subMeshName;
				return true;
			}
		}

		return false;
	}

	SubMesh & Mesh::GetSubMesh(const uint16 index) const
	{
		return *m_subMeshes[index];
	}

	SubMesh* Mesh::GetSubMesh(const std::string & name)
	{
		if (const auto index = m_subMeshNames.find(name); index != m_subMeshNames.end())
		{
			return &GetSubMesh(index->second);
		}

		return nullptr;
	}

	void Mesh::DestroySubMesh(const uint16 index)
	{
		m_skinnedShadowGeometry.reset();

		// Get iterator and advance
		auto subMeshIt = m_subMeshes.begin();
		if (index > 0)
		{
			std::advance(subMeshIt, index);
		}

		// Remove sub mesh at the given index
		m_subMeshes.erase(subMeshIt);

		// Fix name index map. The map is unordered, so every entry has to be visited: names of
		// later sub meshes may come before or after the removed one.
		for (auto it = m_subMeshNames.begin(); it != m_subMeshNames.end(); )
		{
			if (it->second == index)
			{
				it = m_subMeshNames.erase(it);
				continue;
			}

			if (it->second > index)
			{
				it->second--;
			}

			++it;
		}
	}

	void Mesh::DestroySubMesh(const std::string & name)
	{
		if (const auto index = m_subMeshNames.find(name); index != m_subMeshNames.end())
		{
			// The index overload erases the name entry itself, which invalidates the iterator.
			DestroySubMesh(index->second);
		}
	}

	void Mesh::SetBounds(const AABB& bounds)
	{
		m_aabb = bounds;
		m_boundRadius = GetBoundingRadiusFromAABB(m_aabb);
	}

	int32 Mesh::GetSubMeshIndex(const String& name) const
	{
		const auto i = m_subMeshNames.find(name);
		if (i == m_subMeshNames.end())
		{
			return -1;
		}

		return i->second;
	}

	void Mesh::SetSkeletonName(const String& skeletonName)
	{
		if (m_skeletonName == skeletonName)
		{
			return;
		}

		m_skeletonName = skeletonName;
		if (m_skeletonName.empty())
		{
			m_skeleton.reset();
		}
		else
		{
			m_skeleton = SkeletonMgr::Get().Load(m_skeletonName + ".skel");
			if (!m_skeleton)
			{
				WLOG("Failed to load skeleton '" << m_skeletonName << "' for mesh '" << m_name << "' - mesh will not be animated!");
				return;
			}

			m_boneMatrices.resize(m_skeleton->GetNumBones());
			m_skeleton->GetBoneMatrices(m_boneMatrices.data());
			m_boneMatricesBuffer = GraphicsDevice::Get().CreateConstantBuffer(sizeof(Matrix4) * m_skeleton->GetNumBones(), m_boneMatrices.data());
		}
	}

	void Mesh::SetSkeleton(SkeletonPtr& skeleton)
	{
		m_skeleton = skeleton;
		m_skeletonName = skeleton ? skeleton->GetName() : "";

		m_boneMatrices.resize(m_skeleton->GetNumBones());
		m_skeleton->GetBoneMatrices(m_boneMatrices.data());
		m_boneMatricesBuffer = GraphicsDevice::Get().CreateConstantBuffer(sizeof(Matrix4) * m_skeleton->GetNumBones(), m_boneMatrices.data());
	}

	void Mesh::AddBoneAssignment(const VertexBoneAssignment& vertBoneAssign)
	{
		// Kept in insertion order; NormalizeBoneAssignments sorts by vertex before compiling.
		m_boneAssignments.emplace_back(vertBoneAssign.vertexIndex, vertBoneAssign);
		m_boneAssignmentsOutOfDate = true;
	}

	void Mesh::ClearBoneAssignments()
	{
		m_boneAssignments.clear();
		m_boneAssignmentsOutOfDate = true;
	}

	void Mesh::NotifySkeleton(const SkeletonPtr& skeleton)
	{
		m_skeleton = skeleton;
		m_skeletonName = skeleton ? skeleton->GetName() : "";
	}

	constexpr uint16 MaxBlendWeights = 4;

	uint16 Mesh::NormalizeBoneAssignments(uint64 vertexCount, VertexBoneAssignmentList& assignments) const
	{
		// Sort by vertex; stable, so assignments of one vertex keep their insertion order as they
		// did in the multimap this used to be. Files are already sorted, so this is usually a check.
		const auto byVertex = [](const auto& a, const auto& b) { return (a.first) < (b.first); };
		if (!std::is_sorted(assignments.begin(), assignments.end(), byVertex))
		{
			std::stable_sort(assignments.begin(), assignments.end(), byVertex);
		}

		// One pass over the sorted assignments, a group of equal vertex indices at a time: this runs
		// on every skinned mesh load, so no per-vertex lookups.
		uint16 maxBones = 0;
		bool hasNonSkinnedVertices = false;
		bool removedAny = false;
		std::vector<VertexBoneAssignmentList::value_type*> group;

		// Trimmed entries get this key and are compacted away after the pass.
		constexpr size_t removedKey = std::numeric_limits<size_t>::max();

		size_t next = 0;
		for (size_t v = 0; v < vertexCount; ++v)
		{
			group.clear();
			for (; next < assignments.size() && assignments[next].first <= v; ++next)
			{
				if (assignments[next].first == v)
				{
					group.push_back(&assignments[next]);
				}
			}

			if (group.empty())
			{
				hasNonSkinnedVertices = true;
				continue;
			}

			// Note this records maxBones even if they exceed the limit
			maxBones = std::max(maxBones, static_cast<uint16>(std::min<size_t>(group.size(), std::numeric_limits<uint16>::max())));

			if (group.size() > MaxBlendWeights)
			{
				// Too many bone assignments on this vertex: remove the lowest weights. The stable sort
				// keeps file order among equal weights, so the same ones go as before.
				std::stable_sort(group.begin(), group.end(), [](const auto& a, const auto& b) { return a->second.weight < b->second.weight; });

				const size_t numToRemove = group.size() - MaxBlendWeights;
				for (size_t r = 0; r < numToRemove; ++r)
				{
					group[r]->first = removedKey;
				}
				group.erase(group.begin(), group.begin() + numToRemove);
				removedAny = true;
			}

			float totalWeight = 0;
			for (const auto& assignment : group)
			{
				totalWeight += assignment->second.weight;
			}

			// Now normalise if total weight is outside tolerance
			if (fabs(1.0f - totalWeight) >= FLT_EPSILON)
			{
				for (const auto& assignment : group)
				{
					assignment->second.weight = assignment->second.weight / totalWeight;
				}
			}
		}

		if (removedAny)
		{
			std::erase_if(assignments, [](const auto& assignment) { return assignment.first == removedKey; });
		}

		if (maxBones > MaxBlendWeights)
		{
			WLOG("Mesh " << m_name << " includes vertices with more than " << MaxBlendWeights << " bone assignments. The lowest bone assignments beyond this limit have been removed on load; re-save it with mmo_edit --resave-mesh to stop paying for that.");
			maxBones = MaxBlendWeights;
		}

		if (hasNonSkinnedVertices)
		{
			ELOG("Mesh " << m_name << " includes vertices without bone assignments, which will produce errors in animations as those will not be transformed at all!");
		}

		return maxBones;
	}

	void Mesh::CompileBoneAssignments()
	{
		if (sharedVertexData)
		{
			if (const uint16 maxBones = NormalizeBoneAssignments(sharedVertexData->vertexCount, m_boneAssignments); maxBones != 0)
			{
				CompileBoneAssignments(m_boneAssignments, maxBones, sharedBlendIndexToBoneIndexMap, sharedVertexData.get());
			}
		}

		m_boneAssignmentsOutOfDate = false;
	}

	void Mesh::UpdateCompiledBoneAssignments()
	{
		if (m_boneAssignmentsOutOfDate)
		{
			CompileBoneAssignments();
		}

		for (const auto& subMesh : m_subMeshes)
		{
			if (subMesh->BoneAssignmentsOutOfDate())
			{
				subMesh->CompileBoneAssignments();
			}
		}
	}

	void Mesh::InitAnimationState(AnimationStateSet& animationState)
	{
		if (m_skeleton)
		{
			m_skeleton->InitAnimationState(animationState);
			UpdateCompiledBoneAssignments();
		}
	}

	void Mesh::BuildIndexMap(const VertexBoneAssignmentList& boneAssignments, IndexMap& boneIndexToBlendIndexMap, IndexMap& blendIndexToBoneIndexMap)
	{
		if (boneAssignments.empty())
		{
			// Just in case
			boneIndexToBlendIndexMap.clear();
			blendIndexToBoneIndexMap.clear();
			return;
		}

		typedef std::set<uint16> BoneIndexSet;
		BoneIndexSet usedBoneIndices;

		// Collect actually used bones
		for (const auto& [vertexIndex, boneIndex, weight] : boneAssignments | std::views::values)
		{
			usedBoneIndices.insert(boneIndex);
		}

		// Allocate space for index map
		blendIndexToBoneIndexMap.resize(usedBoneIndices.size());
		boneIndexToBlendIndexMap.resize(*usedBoneIndices.rbegin() + 1);

		// Make index map between bone index and blend index
		unsigned short blendIndex = 0;
		for (auto itBoneIndex = usedBoneIndices.begin(); itBoneIndex != usedBoneIndices.end(); ++itBoneIndex, ++blendIndex)
		{
			boneIndexToBlendIndexMap[*itBoneIndex] = blendIndex;
			blendIndexToBoneIndexMap[blendIndex] = *itBoneIndex;
		}
	}

	void Mesh::CompileBoneAssignments(const VertexBoneAssignmentList& boneAssignments, const uint16 numBlendWeightsPerVertex, IndexMap& blendIndexToBoneIndexMap, const VertexData* targetVertexData)
	{
		// Create or reuse blend weight / indexes buffer
		// Indices are always a UBYTE4 no matter how many weights per vertex
		// Weights are more specific though since they are floats
		VertexDeclaration* decl = targetVertexData->vertexDeclaration;
		VertexBufferBinding* bind = targetVertexData->vertexBufferBinding;
		unsigned short bindIndex;

		IndexMap boneIndexToBlendIndexMap;
		BuildIndexMap(boneAssignments, boneIndexToBlendIndexMap, blendIndexToBoneIndexMap);

		if (const VertexElement* testElem = decl->FindElementBySemantic(VertexElementSemantic::BlendIndices))
		{
			// Already have a buffer, unset it & delete elements
			bindIndex = testElem->GetSource();
			// unset will cause deletion of buffer
			bind->UnsetBinding(bindIndex);
			decl->RemoveElement(VertexElementSemantic::BlendIndices);
			decl->RemoveElement(VertexElementSemantic::BlendWeights);
		}
		else
		{
			bindIndex = bind->GetNextIndex();
		}

		const VertexBufferPtr vertexBuffer = GraphicsDevice::Get().CreateVertexBuffer(targetVertexData->vertexCount, sizeof(unsigned char) * 4 + sizeof(float) * numBlendWeightsPerVertex, BufferUsage::DynamicWriteOnlyDiscardable);
		bind->SetBinding(bindIndex, vertexBuffer);

		const VertexElement* pIdxElem, * pWeightElem;

		// add new vertex elements
		if (const VertexElement* firstElem = decl->GetElement(0); firstElem->GetSemantic() == VertexElementSemantic::Position)
		{
			unsigned short insertPoint = 1;
			while (insertPoint < decl->GetElementCount() && decl->GetElement(insertPoint)->GetSource() == firstElem->GetSource())
			{
				++insertPoint;
			}

			const VertexElement& idxElem = decl->InsertElement(insertPoint, bindIndex, 0, VertexElementType::UByte4, VertexElementSemantic::BlendIndices);
			const VertexElement& wtElem =
				decl->InsertElement(insertPoint + 1, bindIndex, sizeof(unsigned char) * 4, VertexElement::MultiplyTypeCount(VertexElementType::Float1, numBlendWeightsPerVertex), VertexElementSemantic::BlendWeights);
			pIdxElem = &idxElem;
			pWeightElem = &wtElem;
		}
		else
		{
			const VertexElement& idxElem =
				decl->AddElement(bindIndex, 0, VertexElementType::UByte4, VertexElementSemantic::BlendIndices);
			const VertexElement& wtElem =
				decl->AddElement(bindIndex, sizeof(unsigned char) * 4,
					VertexElement::MultiplyTypeCount(VertexElementType::Float1, numBlendWeightsPerVertex),
					VertexElementSemantic::BlendWeights);
			pIdxElem = &idxElem;
			pWeightElem = &wtElem;
		}

		// Assign data
		auto i = boneAssignments.begin();
		const auto end = boneAssignments.end();
		auto pBase = static_cast<unsigned char*>(vertexBuffer->Map(LockOptions::Discard));

		// Iterate by vertex
		float* pWeight;
		uint8* pIndex;
		for (size_t v = 0; v < targetVertexData->vertexCount; ++v)
		{
			/// Convert to specific pointers
			pWeightElem->BaseVertexPointerToElement(pBase, &pWeight);
			pIdxElem->BaseVertexPointerToElement(pBase, &pIndex);

			// Initialize vertex pointer
			*pIndex++ = 0;
			*pIndex++ = 0;
			*pIndex++ = 0;
			*pIndex++ = 0;
			pIndex -= 4;

			for (uint16 bone = 0; bone < numBlendWeightsPerVertex; ++bone)
			{
				// Do we still have data for this vertex?
				if (i != end && i->second.vertexIndex == v)
				{
					// If so, write weight
					*pWeight++ = i->second.weight;
					*pIndex++ = static_cast<unsigned char>(i->second.boneIndex) + 1;
					++i;
				}
				else
				{
					// Ran out of assignments for this vertex, use weight 0 to indicate empty.
					// If no bones are defined (an error in itself) set bone 0 as the assigned bone. 
					*pWeight++ = (bone == 0) ? 1.0f : 0.0f;
					*pIndex++ = 0;
				}
			}
			pBase += vertexBuffer->GetVertexSize();
		}

		vertexBuffer->Unmap();
	}
}

namespace mmo
{
	void AppendPlacedSoundEmitters(const Mesh& mesh, const Vector3& position, const Quaternion& orientation, const Vector3& scale, std::vector<PlacedSoundEmitter>& out)
	{
		for (const MeshSoundEmitter& emitter : mesh.GetSoundEmitters())
		{
			const Vector3 scaled(emitter.offset.x * scale.x, emitter.offset.y * scale.y, emitter.offset.z * scale.z);
			out.push_back(PlacedSoundEmitter{ emitter.soundEntryId, position + orientation * scaled, emitter.volume, emitter.maxDistance });
		}
	}
}
