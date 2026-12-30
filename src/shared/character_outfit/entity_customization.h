// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/character_customization/customizable_avatar_definition.h"

namespace mmo
{
	class Entity;

	/// @brief Applies the chosen hair, face, skin and so on of a character to its entity. Lives only for the call of
	///        AvatarConfiguration::Apply.
	class EntityCustomization final : public CustomizationPropertyGroupApplier
	{
	public:
		/// @param entity The entity of the character. It has to render the base mesh of the avatar definition.
		explicit EntityCustomization(Entity& entity);

	public:
		/// @brief Shows the chosen parts of a group and hides its others. Without a choice the first one is shown.
		void Apply(const VisibilitySetPropertyGroup& group, const AvatarConfiguration& configuration) override;

		/// @brief Sets the materials of the chosen option.
		void Apply(const MaterialOverridePropertyGroup& group, const AvatarConfiguration& configuration) override;

		/// @brief Does nothing, no avatar uses it yet.
		void Apply(const ScalarParameterPropertyGroup& group, const AvatarConfiguration& configuration) override;

	private:
		Entity& m_entity;
	};
}
