// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "mesh_instance_data.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <vector>

namespace mmo
{
	class Renderable;

	/// @brief One draw of a queued renderable collection: either a single renderable drawn on its own,
	///        or several consecutive ones collapsed into one hardware-instanced draw.
	struct InstancedDrawRun
	{
		/// @brief Index of the run's first renderable in the collection.
		uint32 first { 0 };

		/// @brief Number of renderables covered by the run.
		uint32 count { 0 };

		/// @brief First instance of the run in the batcher's instance data. Only valid if IsInstanced().
		uint32 instanceStart { 0 };

		/// @brief Number of instances of the run, or 0 if the renderable is drawn on its own.
		uint32 instanceCount { 0 };

		/// @brief Number of indices that draw the whole run from shared buffers in one call, starting at the first
		///        renderable's first index. 0 unless the run is joined that way (see Renderable::GetJoinableIndices).
		size_t joinedIndexCount { 0 };

		/// @brief Whether the run's instances are mirrored (see RenderOperation::mirrored).
		bool mirrored { false };

		/// @brief Whether the run is drawn with the batcher's instance data.
		[[nodiscard]] bool IsInstanced() const { return instanceCount > 0; }
	};

	/// @brief Collapses neighbouring renderables which draw the same geometry with the same material
	///        into instanced draws.
	/// @details A camp or a forest repeats a few meshes many times (fence posts, crates, trees per
	///          foliage cell), and every shadow cascade draws all of them again. The render queue sorts
	///          equal material and geometry next to each other, so finding the runs is one linear walk.
	///
	///          The merged parts of a town lie in shared buffers, sorted by material and area. Neighbours there
	///          become one draw of a longer range of indices.
	///
	///          Merging never changes the picture: the instanced vertex shader does the same maths as
	///          the default one with the instance matrix in place of the per-object matrix. It is
	///          evaluated per pass, so visibility stays per object and moving objects need no rebuild.
	///
	///          Main thread only: reading a world transform may update the scene node's cache.
	class InstanceBatcher final : public NonCopyable
	{
	public:
		/// @brief Splits a collection into draw runs and gathers the instance data of the merged ones.
		/// @param renderables The renderables in draw order.
		void Build(const std::vector<Renderable*>& renderables);

		/// @brief Gets the runs of the last Build call, covering every renderable once and in order.
		[[nodiscard]] const std::vector<InstancedDrawRun>& GetRuns() const { return m_runs; }

		/// @brief Gets the instance data of all instanced runs of the last Build call.
		[[nodiscard]] const std::vector<MeshInstanceData>& GetInstances() const { return m_instances; }

	private:
		std::vector<InstancedDrawRun> m_runs;
		std::vector<MeshInstanceData> m_instances;
	};
}
