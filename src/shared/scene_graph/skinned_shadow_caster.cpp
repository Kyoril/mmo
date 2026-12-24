// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "skinned_shadow_caster.h"

#include "render_operation.h"
#include "render_queue.h"
#include "skinned_shadow_geometry.h"
#include "sub_entity.h"

namespace mmo
{
	void SkinnedShadowCaster::Begin(SkinnedShadowGeometry& geometry)
	{
		m_geometry = &geometry;
		for (Parts& parts : m_parts)
		{
			parts.Begin();
		}
	}

	bool SkinnedShadowCaster::Add(SubEntity& subEntity, const uint16 part)
	{
		const MaterialPtr material = subEntity.GetMaterial();
		if (!material || material->GetType() == MaterialType::Masked || material->IsTranslucent() || material->IsWireframe()
			|| !material->GetVertexShader(VertexShaderType::SkinnedHigh) || !m_geometry->HasPart(part))
		{
			return false;
		}

		m_parts[material->IsTwoSided() ? 1 : 0].Add(subEntity, part);
		return true;
	}

	void SkinnedShadowCaster::Queue(RenderQueue& renderQueue, const uint8 groupId)
	{
		for (Parts& parts : m_parts)
		{
			parts.Queue(*m_geometry, renderQueue, groupId);
		}
	}

	void SkinnedShadowCaster::Parts::Begin()
	{
		m_first = nullptr;
		m_parts.clear();
	}

	void SkinnedShadowCaster::Parts::Add(SubEntity& subEntity, const uint16 part)
	{
		if (!m_first)
		{
			m_first = &subEntity;
		}
		m_parts.push_back(part);
	}

	void SkinnedShadowCaster::Parts::Queue(SkinnedShadowGeometry& geometry, RenderQueue& renderQueue, const uint8 groupId)
	{
		if (m_parts.size() < 2)
		{
			// Nothing to join, and no reason to keep triangles for it
			m_indices.reset();
			if (m_first)
			{
				renderQueue.AddRenderable(*m_first, groupId);
			}
			return;
		}

		if (!m_indices || m_geometry != &geometry || m_indexedParts != m_parts)
		{
			m_indices = geometry.GetIndices(m_parts);
			m_indexedParts = m_parts;
			m_geometry = &geometry;
		}

		renderQueue.AddRenderable(*this, groupId);
	}

	void SkinnedShadowCaster::Parts::PrepareRenderOperation(RenderOperation& operation)
	{
		m_first->PrepareRenderOperation(operation);
		operation.vertexData = &m_geometry->GetVertexData();
		operation.indexData = m_indices.get();
	}

	const Matrix4& SkinnedShadowCaster::Parts::GetWorldTransform() const
	{
		return m_first->GetWorldTransform();
	}

	float SkinnedShadowCaster::Parts::GetSquaredViewDepth(const Camera& camera) const
	{
		return m_first->GetSquaredViewDepth(camera);
	}

	bool SkinnedShadowCaster::Parts::GetCastsShadows() const
	{
		return m_first->GetCastsShadows();
	}

	MaterialPtr SkinnedShadowCaster::Parts::GetMaterial() const
	{
		return m_first->GetMaterial();
	}
}
