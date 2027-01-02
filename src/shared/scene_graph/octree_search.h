// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "octree.h"

#include "base/non_copyable.h"
#include "base/task_system.h"
#include "base/typedefs.h"

#include <algorithm>
#include <vector>

namespace mmo
{
	/// @brief Searches an octree with the worker pool and finds the same in the same order as one thread would.
	/// @details The calling thread cuts the tree into parts of roughly equal size, every part is searched into a
	///          list of its own, and the lists are put together in the order of the parts. What is searched for says
	///          a search object:
	///          - uint32 GetRootState() const: the state the root is searched with. It is never left out.
	///          - uint32 Enter(const Octree& octant, uint32 parentState) const: the state to search an octant with,
	///            0 to leave it out with everything below it.
	///          - void Collect(const Octree& octant, uint32 state, std::vector<TFound>& found) const: adds what is
	///            found among the nodes directly in the octant.
	///          - void ForEachChild(const Octree& octant, TFunction function) const: visits the children in order.
	///
	///          All of these run on several threads at once, so they only read: no lazily updated value (world bounds,
	///          transforms, camera planes) and no signal. See docs/threading.md.
	/// @tparam TFound What the search collects.
	template <typename TFound>
	class OctreeSearch final : public NonCopyable
	{
	public:
		/// @brief Runs a search to its end.
		/// @param root The tree. Nobody may change it or its objects meanwhile.
		/// @param search What is searched for, see the class.
		/// @param useWorkers Whether the worker pool may help. Small trees are searched by the calling thread anyway.
		/// @param outFound Receives what was found (cleared first).
		template <typename TSearch>
		void Run(const Octree& root, const TSearch& search, const bool useWorkers, std::vector<TFound>& outFound)
		{
			outFound.clear();

			if (!useWorkers || !TaskSystem::Get().IsInitialized() || root.GetNumNodes() < MinNodesForWorkers)
			{
				Walk(root, search.GetRootState(), search, outFound);
				return;
			}

			m_parts.clear();
			Split(root, search.GetRootState(), search);
			if (m_found.size() < m_parts.size())
			{
				m_found.resize(m_parts.size());
			}

			TaskSystem::Get().ParallelFor(m_parts.size(), 1, [this, &search](const size_t begin, const size_t end)
			{
				for (size_t i = begin; i < end; ++i)
				{
					const Part& part = m_parts[i];
					std::vector<TFound>& found = m_found[i].objects;
					found.clear();
					if (part.withChildren)
					{
						Walk(*part.octant, part.state, search, found);
					}
					else
					{
						search.Collect(*part.octant, part.state, found);
					}
				}
			});

			for (size_t i = 0; i < m_parts.size(); ++i)
			{
				outFound.insert(outFound.end(), m_found[i].objects.begin(), m_found[i].objects.end());
			}
		}

	private:
		/// Fewer nodes than this take less time than waking the workers up.
		static constexpr size_t MinNodesForWorkers = 1024;

		/// Octants with at most this many nodes are not cut further.
		static constexpr size_t MaxNodesPerPart = 128;

		/// @brief A piece of the tree that one thread searches.
		struct Part
		{
			const Octree* octant { nullptr };
			uint32 state { 0 };
			/// Whether the piece is everything below the octant, or only the nodes directly in it.
			bool withChildren { false };
		};

		/// @brief What was found in a part. On a cache line of its own, since threads add to neighbours at the same time.
		struct alignas(64) Found
		{
			std::vector<TFound> objects;
		};

		template <typename TSearch>
		static void Walk(const Octree& octant, const uint32 state, const TSearch& search, std::vector<TFound>& found)
		{
			search.Collect(octant, state, found);
			search.ForEachChild(octant, [&](const Octree& child)
			{
				if (child.GetNumNodes() == 0)
				{
					return;
				}

				if (const uint32 childState = search.Enter(child, state))
				{
					Walk(child, childState, search, found);
				}
			});
		}

		/// Goes through the tree in the order of Walk, but notes the work down instead of doing it.
		template <typename TSearch>
		void Split(const Octree& octant, const uint32 state, const TSearch& search)
		{
			if (octant.GetNumNodes() <= MaxNodesPerPart)
			{
				m_parts.push_back(Part { &octant, state, true });
				return;
			}

			if (!octant.m_nodes.empty())
			{
				m_parts.push_back(Part { &octant, state, false });
			}

			search.ForEachChild(octant, [&](const Octree& child)
			{
				if (child.GetNumNodes() == 0)
				{
					return;
				}

				if (const uint32 childState = search.Enter(child, state))
				{
					Split(child, childState, search);
				}
			});
		}

	private:
		// Kept for their capacity
		std::vector<Part> m_parts;
		std::vector<Found> m_found;
	};
}
