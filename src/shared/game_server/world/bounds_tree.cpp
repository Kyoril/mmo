// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "bounds_tree.h"

#include <algorithm>

namespace mmo
{
	void BoundsTree::Build(const std::vector<AABB>& bounds)
	{
		m_entries.clear();
		m_nodes.clear();
		if (bounds.empty())
		{
			return;
		}

		m_entries.reserve(bounds.size());
		for (const AABB& box : bounds)
		{
			m_entries.push_back({ box, static_cast<uint32>(m_entries.size()) });
		}

		m_nodes.emplace_back();
		BuildNode(0, 0, static_cast<uint32>(m_entries.size()));
		m_nodes.shrink_to_fit();
	}

	void BoundsTree::BuildNode(const uint32 nodeIndex, const uint32 begin, const uint32 end)
	{
		// Of the doubled centers, which sort the same way.
		Vector3 lowest = m_entries[begin].bounds.min + m_entries[begin].bounds.max;
		Vector3 highest = lowest;
		AABB all = m_entries[begin].bounds;
		for (uint32 i = begin; i < end; ++i)
		{
			const AABB& box = m_entries[i].bounds;
			const Vector3 center = box.min + box.max;
			all.min = TakeMinimum(all.min, box.min);
			all.max = TakeMaximum(all.max, box.max);
			lowest = TakeMinimum(lowest, center);
			highest = TakeMaximum(highest, center);
		}
		m_nodes[nodeIndex].bounds = all;

		if (end - begin <= MaxLeafEntries)
		{
			m_nodes[nodeIndex].first = begin;
			m_nodes[nodeIndex].count = end - begin;
			return;
		}

		const Vector3 extent = highest - lowest;
		float Vector3::* const axis = extent.x >= extent.y && extent.x >= extent.z ? &Vector3::x : (extent.z >= extent.y ? &Vector3::z : &Vector3::y);
		const uint32 middle = begin + (end - begin) / 2;
		std::nth_element(m_entries.begin() + begin, m_entries.begin() + middle, m_entries.begin() + end, [axis](const Entry& a, const Entry& b)
		{
			return a.bounds.min.*axis + a.bounds.max.*axis < b.bounds.min.*axis + b.bounds.max.*axis;
		});

		// The nodes move when the vector grows, so no reference to one is kept.
		const auto children = static_cast<uint32>(m_nodes.size());
		m_nodes.resize(m_nodes.size() + 2);
		m_nodes[nodeIndex].first = children;
		BuildNode(children, begin, middle);
		BuildNode(children + 1, middle, end);
	}
}
