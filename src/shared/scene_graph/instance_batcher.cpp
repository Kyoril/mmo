// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "instance_batcher.h"

#include "renderable.h"

namespace mmo
{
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

			index += run.count;
			m_runs.push_back(run);
		}
	}
}
