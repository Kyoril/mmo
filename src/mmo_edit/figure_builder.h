// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "figure_look.h"

namespace mmo
{
	class AnimationState;
	class Entity;
	class Scene;

	/// @brief Creates a creature or character as the client shows it: customized, dressed, weapons put away.
	/// @param look What it looks like, see DescribeCreature and DescribeCharacter.
	/// @param name Unique name of the entity in the scene.
	/// @return The entity, not attached to a node and without its scale, or nullptr if its files cannot be loaded.
	[[nodiscard]] Entity* BuildFigure(Scene& scene, const ClientLooks& looks, const FigureLook& look, const String& name);

	/// @brief Lets a figure play a clip in a loop.
	/// @return The running clip, to be advanced by the caller, or nullptr if the figure does not have it.
	AnimationState* PlayFigureAnimation(Entity& figure, const String& clip);
}
