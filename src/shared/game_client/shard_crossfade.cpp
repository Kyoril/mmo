// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_crossfade.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	void ShardCrossfade::Begin(std::vector<std::shared_ptr<ShardFadeTarget>> old)
	{
		// Whatever is left of an earlier change has no stand-in to wait for any more.
		for (Leaving& leaving : m_leaving)
		{
			StartFading(leaving);
		}

		m_coming.clear();
		m_hasArrived = false;
		m_secondsSinceArrival = 0.0f;

		for (std::shared_ptr<ShardFadeTarget>& target : old)
		{
			target->LeaveWorld();
			m_leaving.push_back({ std::move(target) });
		}
	}

	void ShardCrossfade::Add(std::shared_ptr<ShardFadeTarget> target)
	{
		std::vector<ShardStandIn> candidates;
		std::vector<Leaving*> owners;
		for (Leaving& leaving : m_leaving)
		{
			if (!leaving.isFading && !leaving.standIn)
			{
				candidates.push_back(leaving.target->Describe());
				owners.push_back(&leaving);
			}
		}

		if (const std::optional<size_t> match = FindStandIn(target->Describe(), candidates))
		{
			// Half faded in by the change before, it goes on from there.
			if (const float opacity = owners[*match]->target->GetOpacity(); opacity < 1.0f)
			{
				target->SetOpacity(opacity);
				m_coming.push_back(target);
			}
			owners[*match]->standIn = std::move(target);
			return;
		}

		target->SetOpacity(0.0f);
		m_coming.push_back(std::move(target));
	}

	void ShardCrossfade::SetArrived()
	{
		m_hasArrived = true;
		m_secondsSinceArrival = 0.0f;
		for (Leaving& leaving : m_leaving)
		{
			if (!leaving.standIn)
			{
				StartFading(leaving);
			}
		}
	}

	void ShardCrossfade::Update(const float deltaTime)
	{
		if (!IsActive())
		{
			return;
		}

		if (m_hasArrived)
		{
			m_secondsSinceArrival += deltaTime;
		}

		const float step = deltaTime / FadeSeconds;
		std::erase_if(m_leaving, [this, deltaTime, step](Leaving& leaving)
		{
			if (!leaving.isFading && leaving.standIn)
			{
				if (leaving.standIn->IsRemoved() || m_secondsSinceArrival >= MaxModelSeconds)
				{
					StartFading(leaving);
				}
				else if (leaving.standIn->IsShown())
				{
					return true;
				}
			}

			leaving.target->Update(deltaTime);
			if (!leaving.isFading)
			{
				return false;
			}

			const float opacity = leaving.target->GetOpacity() - step;
			leaving.target->SetOpacity(std::max(opacity, 0.0f));
			return opacity <= 0.0f;
		});

		std::erase_if(m_coming, [step](const std::shared_ptr<ShardFadeTarget>& target)
		{
			if (target->IsRemoved())
			{
				return true;
			}
			if (!target->IsShown())
			{
				// A model that appears later starts out as visible as the unit is.
				target->SetOpacity(target->GetOpacity());
				return false;
			}

			const float opacity = std::min(target->GetOpacity() + step, 1.0f);
			target->SetOpacity(opacity);
			return opacity >= 1.0f;
		});
	}

	void ShardCrossfade::Clear()
	{
		for (const std::shared_ptr<ShardFadeTarget>& target : m_coming)
		{
			target->SetOpacity(1.0f);
		}
		m_leaving.clear();
		m_coming.clear();
		m_hasArrived = true;
	}

	void ShardCrossfade::StartFading(Leaving& leaving)
	{
		leaving.standIn.reset();
		if (!leaving.isFading)
		{
			leaving.isFading = true;
			leaving.target->BeginFadeOut();
		}
	}
}
