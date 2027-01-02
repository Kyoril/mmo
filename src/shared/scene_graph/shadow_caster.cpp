// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shadow_caster.h"

#include "camera.h"
#include "movable_object.h"

#include "base/macros.h"

#include <algorithm>

namespace mmo
{
	ShadowCasterFilter::ShadowCasterFilter(const std::vector<ShadowView>& views)
	{
		ASSERT(views.size() <= MaxViews);

		m_region.SetNull();
		m_views.reserve(views.size());
		for (const ShadowView& view : views)
		{
			ASSERT(view.camera);
			m_views.push_back(View { CachedFrustumPlanes(*view.camera), view.minCasterWorldRadius });

			const Vector3* corners = view.camera->GetWorldSpaceCorners();
			for (int corner = 0; corner < 8; ++corner)
			{
				m_region.Combine(corners[corner]);
			}
		}
	}

	uint32 ShadowCasterFilter::GetViews(const AABB& bounds, const uint32 candidates) const
	{
		if (!m_region.Intersects(bounds))
		{
			return 0;
		}

		uint32 result = 0;
		for (size_t i = 0; i < m_views.size(); ++i)
		{
			const uint32 bit = 1u << i;
			if ((candidates & bit) != 0 && m_views[i].planes.IsVisible(bounds))
			{
				result |= bit;
			}
		}

		return result;
	}

	uint32 ShadowCasterFilter::Test(const MovableObject& object, const uint32 candidates, const bool isInCandidates) const
	{
		if (!object.ShouldBeVisible() || !object.IsCastingShadows())
		{
			return 0;
		}

		if (object.HasOutdatedWorldBounds())
		{
			return candidates | OutdatedBounds;
		}

		return GetViewsForSize(object, isInCandidates ? candidates : GetViews(object.GetWorldBoundingBox(false), candidates));
	}

	void ShadowCasterFilter::Resolve(std::vector<ShadowCaster>& casters) const
	{
		std::erase_if(casters, [this](ShadowCaster& caster)
		{
			if ((caster.views & OutdatedBounds) != 0)
			{
				caster.views = GetViewsForSize(*caster.object, GetViews(caster.object->GetWorldBoundingBox(true), caster.views & ~OutdatedBounds));
			}

			return caster.views == 0;
		});
	}

	uint32 ShadowCasterFilter::GetViewsForSize(const MovableObject& object, const uint32 candidates) const
	{
		uint32 result = candidates;
		for (size_t i = 0; i < m_views.size(); ++i)
		{
			const uint32 bit = 1u << i;
			if ((candidates & bit) != 0 && m_views[i].minCasterWorldRadius > 0.0f && object.GetShadowCasterRadius() < m_views[i].minCasterWorldRadius)
			{
				result &= ~bit;
			}
		}

		return result;
	}
}
