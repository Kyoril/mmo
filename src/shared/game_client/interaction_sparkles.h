// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "interaction_sparkle_area.h"

#include "base/non_copyable.h"
#include "base/typedefs.h"

namespace mmo
{
	class Scene;
	class SceneNode;
	class ParticleSystem;

	/// @brief The sparkle around everything the player can use or loot. Objects and bodies share it, so
	///	that it looks the same everywhere. Exists as long as the thing can be used. Main thread only.
	class InteractionSparkles final : public NonCopyable
	{
	public:
		/// The effect. Its cylinder emitters are authored for the reference size of a sparkle area.
		static constexpr const char* Particles = "Particles/Sparkles.hpar";

	public:
		/// @brief Creates the effect and starts it.
		/// @param scene Scene that owns the object.
		/// @param parent Node of the object. Must outlive this object.
		/// @param name Unique name for the scene objects.
		/// @param area Where it sparkles.
		InteractionSparkles(Scene& scene, SceneNode& parent, const String& name, const InteractionSparkleArea& area);

		/// @brief Removes the effect from the scene.
		~InteractionSparkles();

	public:
		/// @brief Fits the effect to an area, for example after the object has received its real mesh.
		void Fit(const InteractionSparkleArea& area);

	private:
		Scene& m_scene;
		SceneNode* m_node = nullptr;
		ParticleSystem* m_emitter = nullptr;
	};
}
