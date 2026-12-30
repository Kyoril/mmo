// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "entity_customization.h"

#include "scene_graph/entity.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/sub_entity.h"
#include "scene_graph/sub_mesh.h"

namespace mmo
{
	EntityCustomization::EntityCustomization(Entity& entity)
		: m_entity(entity)
	{
	}

	void EntityCustomization::Apply(const VisibilitySetPropertyGroup& group, const AvatarConfiguration& configuration)
	{
		// First, hide all sub entities with the given visibility set tag
		if (!group.subEntityTag.empty())
		{
			for (uint16 i = 0; i < m_entity.GetNumSubEntities(); ++i)
			{
				ASSERT(m_entity.GetMesh()->GetSubMeshCount() == m_entity.GetNumSubEntities());

				SubMesh& subMesh = m_entity.GetMesh()->GetSubMesh(i);
				if (subMesh.HasTag(group.subEntityTag))
				{
					SubEntity* subEntity = m_entity.GetSubEntity(i);
					ASSERT(subEntity);
					subEntity->SetVisible(false);
				}
			}
		}

		const auto it = configuration.chosenOptionPerGroup.find(group.GetId());

		// Determine which value to use: the configured one, or fall back to the
		// first available option so that tagged sub-entities are not left hidden
		// when the configuration is incomplete.
		uint32 chosenValue = 0;
		if (it != configuration.chosenOptionPerGroup.end())
		{
			chosenValue = it->second;
		}
		else if (!group.possibleValues.empty())
		{
			chosenValue = group.possibleValues.front().valueId;
		}
		else
		{
			// No possible values defined — nothing to show
			return;
		}

		// Now make each referenced sub entity visible
		for (const auto& value : group.possibleValues)
		{
			if (value.valueId == chosenValue)
			{
				for (const auto& subEntityName : value.visibleSubEntities)
				{
					if (SubEntity* subEntity = m_entity.GetSubEntity(subEntityName))
					{
						subEntity->SetVisible(true);
					}
				}
			}
		}
	}

	void EntityCustomization::Apply(const MaterialOverridePropertyGroup& group, const AvatarConfiguration& configuration)
	{
		const auto it = configuration.chosenOptionPerGroup.find(group.GetId());
		if (it == configuration.chosenOptionPerGroup.end())
		{
			// Nothing to do here because we have no value set
			return;
		}

		// Now make each referenced sub entity visible
		for (const auto& value : group.possibleValues)
		{
			if (value.valueId == it->second)
			{
				for (const auto& pair : value.subEntityToMaterial)
				{
					if (SubEntity* subEntity = m_entity.GetSubEntity(pair.first))
					{
						MaterialPtr material = MaterialManager::Get().Load(pair.second);
						if (material)
						{
							subEntity->SetMaterial(material);
						}
					}
				}
			}
		}
	}

	void EntityCustomization::Apply(const ScalarParameterPropertyGroup&, const AvatarConfiguration&)
	{
	}
}
