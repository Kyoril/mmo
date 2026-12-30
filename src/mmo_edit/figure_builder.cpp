// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "figure_builder.h"

#include "assets/asset_registry.h"
#include "character_outfit/entity_customization.h"
#include "character_outfit/outfit_applier.h"
#include "game/character_customization/avatar_definition_mgr.h"
#include "log/default_log_levels.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/entity.h"
#include "scene_graph/scene.h"

namespace mmo
{
	namespace
	{
		/// @brief Takes the first option of every group that has none yet.
		void CompleteConfiguration(const CustomizableAvatarDefinition& definition, AvatarConfiguration& configuration)
		{
			const auto complete = [&configuration](const auto& group)
			{
				if (!group.possibleValues.empty())
				{
					configuration.chosenOptionPerGroup.try_emplace(group.GetId(), group.possibleValues.front().valueId);
				}
			};

			for (const auto& property : definition)
			{
				if (property->GetType() == CharacterCustomizationPropertyType::VisibilitySet)
				{
					complete(static_cast<const VisibilitySetPropertyGroup&>(*property));
				}
				else if (property->GetType() == CharacterCustomizationPropertyType::MaterialOverride)
				{
					complete(static_cast<const MaterialOverridePropertyGroup&>(*property));
				}
			}
		}
	}

	Entity* BuildFigure(Scene& scene, const ClientLooks& looks, const FigureLook& look, const String& name)
	{
		const proto::ModelDataEntry* model = looks.models.getById(look.modelId);
		if (!model)
		{
			return nullptr;
		}

		const String meshFile = GetRenderedMeshFile(model->flags(), model->filename());
		if (meshFile.empty() || !AssetRegistry::HasFile(meshFile))
		{
			ELOG("Cannot load the mesh of model " << look.modelId << " (" << model->filename() << ")");
			return nullptr;
		}

		Entity* entity = scene.CreateEntity(name, meshFile);
		if (!entity)
		{
			return nullptr;
		}
		entity->SetCollisionEnabled(false);

		if (model->flags() & model_data_flags::IsCustomizable)
		{
			if (const auto definition = AvatarDefinitionManager::Get().Load(model->filename()))
			{
				AvatarConfiguration configuration;
				for (const auto& [group, option] : look.customization)
				{
					configuration.chosenOptionPerGroup[group] = option;
				}
				if (look.completeCustomization)
				{
					CompleteConfiguration(*definition, configuration);
				}

				EntityCustomization customization(*entity);
				configuration.Apply(customization, *definition);
			}
		}

		const ModelMeshResolver resolveMesh = [&looks](const uint32 modelId)
		{
			const proto::ModelDataEntry* other = looks.models.getById(modelId);
			return other ? GetRenderedMeshFile(other->flags(), other->filename()) : String();
		};
		ItemDisplayAttachmentMap attachments;
		for (const WornDisplay& worn : look.worn)
		{
			if (const proto::ItemDisplayEntry* display = looks.itemDisplays.getById(worn.displayId))
			{
				ApplyOutfitDisplay(scene, *entity, look.modelId, worn.displayId, ToOutfitDisplay(*display), false, worn.hand, resolveMesh, attachments);
			}
		}

		return entity;
	}

	AnimationState* PlayFigureAnimation(Entity& figure, const String& clip)
	{
		if (!figure.HasAnimationState(clip))
		{
			return nullptr;
		}

		AnimationState* state = figure.GetAnimationState(clip);
		state->SetLoop(true);
		state->SetWeight(1.0f);
		state->SetEnabled(true);
		return state;
	}
}
