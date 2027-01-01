// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "instance_batcher.h"

#include "renderable.h"
#include "graphics/vertex_index_data.h"

namespace mmo
{
	namespace
	{
		/// Counts the renderables from index on that one range of indices draws, and sums up their indices.
		uint32 FindJoinedRange(const std::vector<Renderable*>& renderables, const size_t index, size_t& indexCount)
		{
			const Renderable& first = *renderables[index];
			const IndexData* indices = first.GetJoinableIndices();
			if (!indices)
			{
				return 1;
			}

			const auto continues = [&](const Renderable& next, const size_t start)
			{
				const IndexData* nextIndices = next.GetJoinableIndices();
				return nextIndices && nextIndices->indexBuffer == indices->indexBuffer && nextIndices->indexStart == start
					&& next.GetMaterial() == first.GetMaterial()
					&& next.GetCastsShadows() == first.GetCastsShadows()
					&& next.IsExcludedFromDepthPrepass() == first.IsExcludedFromDepthPrepass()
					&& next.GetWorldTransform() == first.GetWorldTransform();
			};

			size_t total = indices->indexCount;
			size_t end = index + 1;
			while (end < renderables.size() && continues(*renderables[end], indices->indexStart + total))
			{
				total += renderables[end]->GetJoinableIndices()->indexCount;
				++end;
			}

			if (end - index > 1)
			{
				indexCount = total;
			}
			return static_cast<uint32>(end - index);
		}
	}

	void InstanceBatcher::Build(const std::vector<Renderable*>& renderables)
	{
		m_runs.clear();
		m_instances.clear();

		const size_t count = renderables.size();
		size_t index = 0;
		while (index < count)
		{
			const Renderable& first = *renderables[index];

			InstancedDrawRun run;
			run.first = static_cast<uint32>(index);
			run.count = 1;

			// The cheap geometry comparison comes first: most neighbours already differ there.
			const void* geometry = first.GetInstancingGeometry();
			if (geometry && index + 1 < count && renderables[index + 1]->GetInstancingGeometry() == geometry)
			{
				const MaterialPtr material = first.GetMaterial();
				const bool castsShadows = first.GetCastsShadows();
				const bool mirrored = first.GetWorldTransform().HasNegativeScale();

				// An instanced draw needs the material's instanced shader variant, which old materials lack.
				if (material && material->GetVertexShader(VertexShaderType::Instanced))
				{
					size_t end = index + 1;
					while (end < count
						&& renderables[end]->GetInstancingGeometry() == geometry
						&& renderables[end]->GetMaterial() == material
						&& renderables[end]->GetCastsShadows() == castsShadows
						&& renderables[end]->GetWorldTransform().HasNegativeScale() == mirrored)
					{
						++end;
					}

					if (end - index > 1)
					{
						run.count = static_cast<uint32>(end - index);
						run.mirrored = mirrored;
						run.instanceStart = static_cast<uint32>(m_instances.size());
						for (size_t i = index; i < end; ++i)
						{
							renderables[i]->AppendInstances(m_instances);
						}
						run.instanceCount = static_cast<uint32>(m_instances.size()) - run.instanceStart;
					}
				}
			}

			if (!run.IsInstanced())
			{
				run.count = FindJoinedRange(renderables, index, run.joinedIndexCount);
			}

			index += run.count;
			m_runs.push_back(run);
		}
	}
}
