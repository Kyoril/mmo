// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "render_queue.h"

#include "movable_object.h"
#include "camera.h"
#include "occlusion_culling.h"
#include "world_model_portal_culling.h"
#include "graphics/vertex_index_data.h"
#include "base/profiler.h"
#include "base/task_system.h"
#include <algorithm>

namespace mmo
{
	void QueuedRenderableCollection::AddRenderable(Renderable& rend)
	{
		m_renderables.push_back(&rend);
		m_sorted = false;
	}

	void QueuedRenderableCollection::Clear()
	{
		m_renderables.clear();
		m_sorted = false;
	}

	void QueuedRenderableCollection::AcceptVisitor(QueuedRenderableVisitor& visitor) const
	{
		for(auto& renderable : m_renderables)
		{
			visitor.Visit(*renderable, m_groupId);
		}
	}

	void QueuedRenderableCollection::SortByMaterial(size_t minRenderablesForSorting)
	{
		// Only sort if we have enough renderables to make it worthwhile
		if (m_sorted || m_renderables.size() < minRenderablesForSorting)
		{
			return;
		}

		// Looking the keys up once per renderable keeps the comparison free of virtual calls and of
		// the reference counting of the returned material pointers.
		m_sortEntries.resize(m_renderables.size());
		SortEntry* entries = m_sortEntries.data();
		const size_t count = m_renderables.size();
		for (size_t i = 0; i < count; ++i)
		{
			Renderable* renderable = m_renderables[i];
			entries[i].material = renderable->GetMaterial().get();
			const IndexData* joinable = renderable->GetJoinableIndices();
			entries[i].geometry = joinable ? joinable->indexBuffer.get() : renderable->GetInstancingGeometry();
			entries[i].order = joinable ? joinable->indexStart : 0;
			entries[i].renderable = renderable;
		}

		// Equal materials next to each other save state changes, and equal geometry within a material
		// lets InstanceBatcher merge the draws, as do neighbours in shared buffers. The sort is stable to preserve the original order of
		// everything else, and null materials go to the end.
		std::stable_sort(entries, entries + count,
			[](const SortEntry& a, const SortEntry& b) -> bool
			{
				if (a.material != b.material)
				{
					if (!a.material || !b.material)
					{
						return a.material != nullptr;
					}

					return a.material < b.material;
				}

				return a.geometry != b.geometry ? a.geometry < b.geometry : a.order < b.order;
			});

		for (size_t i = 0; i < count; ++i)
		{
			m_renderables[i] = entries[i].renderable;
		}

		m_sorted = true;
	}

	void QueuedRenderableCollection::SortByDepth(const Camera& camera)
	{
		m_depthEntries.clear();
		for (Renderable* renderable : m_renderables)
		{
			m_depthEntries.emplace_back(renderable->GetSquaredViewDepth(camera), renderable);
		}

		std::stable_sort(m_depthEntries.begin(), m_depthEntries.end(),
			[](const auto& a, const auto& b) { return a.first > b.first; });

		for (size_t i = 0; i < m_renderables.size(); ++i)
		{
			m_renderables[i] = m_depthEntries[i].second;
		}
	}

	void RenderPriorityGroup::AddRenderable(Renderable& renderable)
	{
		// TODO: Implement non-solid renderables based on material settings

		AddSolidRenderable(renderable);
	}

	void RenderPriorityGroup::Clear()
	{
		m_solidCollection.Clear();
	}

	void RenderPriorityGroup::AddSolidRenderable(Renderable& renderable)
	{
		m_solidCollection.AddRenderable(renderable);
	}

	void RenderPriorityGroup::SortSolidsByMaterial(size_t minRenderablesForSorting)
	{
		m_solidCollection.SortByMaterial(minRenderablesForSorting);
	}

	void RenderPriorityGroup::SortSolidsByDepth(const Camera& camera)
	{
		m_solidCollection.SortByDepth(camera);
	}

	RenderQueueGroup::RenderQueueGroup(RenderQueue& queue, const uint32 groupId)
		: m_groupId(groupId)
		, m_queue(queue)
		, m_sceneColorSamplers(groupId)
	{
	}

	void RenderQueueGroup::AddSceneColorSampler(Renderable& renderable)
	{
		m_sceneColorSamplers.AddRenderable(renderable);
	}

	void RenderQueueGroup::SortByDepth(const Camera& camera)
	{
		for (const auto& [priority, group] : m_priorityGroups)
		{
			group->SortSolidsByDepth(camera);
		}
	}

	void RenderQueueGroup::Clear()
	{
		m_sceneColorSamplers.Clear();

		for (const auto& [priority, group] : m_priorityGroups)
		{
			group->Clear();
		}
	}

	void RenderQueueGroup::AddRenderable(Renderable& renderable, uint16 priority)
	{
		auto it = m_priorityGroups.find(priority);
		if (it == m_priorityGroups.end())
		{
			it = m_priorityGroups.insert(std::make_pair(priority, std::make_unique<RenderPriorityGroup>(m_groupId))).first;
		}

		it->second->AddRenderable(renderable);
	}

	RenderQueue::RenderQueue()
		: m_defaultGroup(Main)
		, m_defaultRenderablePriority(100)
	{
		m_groups[Main] = std::make_unique<RenderQueueGroup>(*this, Main);
	}

	RenderQueue::~RenderQueue()
	{

	}

	void RenderQueue::Clear()
	{
		for (const auto& group : m_groups)
		{
			group.second->Clear();
		}
		m_samplingSceneColor = false;
	}

	void RenderQueue::AddRenderable(Renderable& renderable, uint8 groupId, uint16 priority)
	{
		RenderQueueGroup* group = GetQueueGroup(groupId);
		ASSERT(group);
		
		if (!renderableQueued(renderable, groupId, priority, *this))
		{
			// TODO: Skip this renderable if the collector works as intended
			//return;
		}

		// The Transparent group is sorted by depth, with one exception: surfaces that sample the scene colour
		// copy are drawn before everything else in it.
		if (groupId >= RenderQueueGroupId::Transparent)
		{
			const MaterialPtr material = renderable.GetMaterial();
			if (material && material->SamplesSceneColor())
			{
				m_samplingSceneColor = true;
				if (groupId == RenderQueueGroupId::Transparent)
				{
					group->AddSceneColorSampler(renderable);
					return;
				}
			}
		}

		group->AddRenderable(renderable, priority);
	}

	void RenderQueue::AddRenderable(Renderable& renderable, uint8 groupId)
	{
		AddRenderable(renderable, groupId, m_defaultRenderablePriority);
	}

	void RenderQueue::AddRenderable(Renderable& renderable)
	{
		AddRenderable(renderable, m_defaultGroup, m_defaultRenderablePriority);
	}

	RenderQueueGroup* RenderQueue::GetQueueGroup(const uint8 groupId)
	{
		const auto groupIt = m_groups.find(groupId);
		if (groupIt == m_groups.end())
		{
			m_groups[groupId] = std::make_unique<RenderQueueGroup>(*this, groupId);
			return m_groups[groupId].get();
		}

		return groupIt->second.get();

	}

	void RenderQueue::Combine(const RenderQueue& other)
	{
		// TODO
	}

	std::vector<String> RenderDebugFilter::hiddenInView;
	std::vector<String> RenderDebugFilter::hiddenInShadows;

	bool RenderDebugFilter::Contains(const std::vector<String>& list, const String& type)
	{
		return std::find(list.begin(), list.end(), type) != list.end();
	}

	std::vector<String> RenderDebugFilter::Parse(const String& commaSeparated)
	{
		std::vector<String> result;
		size_t start = 0;
		while (start <= commaSeparated.size())
		{
			size_t end = commaSeparated.find_first_of(",;", start);
			if (end == String::npos)
			{
				end = commaSeparated.size();
			}

			String token = commaSeparated.substr(start, end - start);
			token.erase(0, token.find_first_not_of(" \t"));
			token.erase(token.find_last_not_of(" \t") + 1);
			if (!token.empty() && token != "0")
			{
				result.push_back(std::move(token));
			}

			start = end + 1;
		}

		return result;
	}

	void RenderQueue::ProcessVisibleObject(MovableObject& movableObject, Camera& camera, const bool onlyShadowCasters, const bool isInView)
	{
		// The frustum first: it sorts out most objects, and only those with listeners have to hear of a camera
		// that does not see them (the grid moves itself under it).
		const AABB& worldBoundingBox = movableObject.GetWorldBoundingBox(true);
		if (!isInView && !movableObject.HasRenderingSignal() && !camera.IsVisible(worldBoundingBox))
		{
			return;
		}

		// Ahead of everything else that is asked about an object: in a town this applies to most of them
		OcclusionVolume* const occlusionVolume = m_occlusionCulling ? movableObject.GetOcclusionVolume() : nullptr;
		if (occlusionVolume && occlusionVolume->IsHidden() && movableObject.ShouldBeVisible())
		{
			occlusionVolume->Include(worldBoundingBox);
			return;
		}

		movableObject.SetCurrentCamera(camera);

		if (!movableObject.IsVisible() || (onlyShadowCasters && !movableObject.IsCastingShadows()))
		{
			return;
		}

		const std::vector<String>& hidden = onlyShadowCasters ? RenderDebugFilter::hiddenInShadows : RenderDebugFilter::hiddenInView;
		if (!hidden.empty() && RenderDebugFilter::Contains(hidden, movableObject.GetMovableType()))
		{
			return;
		}

		if ((movableObject.HasRenderingSignal() && !camera.IsVisible(movableObject.GetWorldBoundingBox(true))) ||
			(m_interiorView && !m_interiorView->CanSee(worldBoundingBox)))
		{
			return;
		}

		if (occlusionVolume)
		{
			occlusionVolume->Include(worldBoundingBox);
		}

		m_queueingShadowCasters = onlyShadowCasters;
		movableObject.PopulateRenderQueue(*this);
		m_queueingShadowCasters = false;
	}

	void RenderQueue::SortByMaterial(size_t minRenderablesForSorting)
	{
		PROFILE_SCOPE("RenderQueue::Sort");

		// Every priority group's collection sorts independently, so fan the sorts out across
		// the worker pool. The comparator only reads stored material pointers (SubEntity,
		// terrain tiles, particles all return plain members), which makes it worker-safe.
		std::vector<RenderPriorityGroup*> priorityGroups;
		size_t renderableCount = 0;
		for (const auto& [groupId, group] : m_groups)
		{
			if (groupId == RenderQueueGroupId::Transparent)
			{
				continue;
			}

			for (const auto& [priority, priorityGroup] : *group)
			{
				priorityGroups.push_back(priorityGroup.get());
				renderableCount += priorityGroup->GetSolids().GetRenderableCount();
			}
		}

		// Sorting a few thousand takes less time than waking the workers up
		constexpr size_t minRenderablesForWorkers = 8192;
		TaskSystem::Get().ParallelFor(priorityGroups.size(), renderableCount < minRenderablesForWorkers ? priorityGroups.size() : 1,
			[&priorityGroups, minRenderablesForSorting](const size_t begin, const size_t end)
			{
				for (size_t i = begin; i < end; ++i)
				{
					priorityGroups[i]->SortSolidsByMaterial(minRenderablesForSorting);
				}
			});
	}
}
