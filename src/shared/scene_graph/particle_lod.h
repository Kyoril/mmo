// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file particle_lod.h
 *
 * @brief The rules that decide how much of an effect is worth its cost.
 *
 * Two things thin out an effect: the graphics options and its size on the screen. Both work on the number of particles
 * that are spawned, so that a change blends in as old particles die.
 */

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	struct EmitterParameters;
	struct ParticleSystemParameters;

	/// @brief For whom an effect matters, which decides how far the graphics options may thin it out.
	enum class ParticleAudience : uint8
	{
		/// @brief Scenery and everything without a known cause: campfires, glitter on objects, gates.
		World,
		/// @brief Caused by the player, or happening to the player.
		Own,
		/// @brief Caused by another player.
		Foreign,
		/// @brief Caused by an enemy, or marking the ground. Players dodge by these effects, no option thins them out.
		Essential
	};

	/// @brief Who caused an effect. A pet stands for its owner.
	enum class EffectSource : uint8
	{
		Unknown,
		LocalPlayer,
		OtherPlayer,
		Creature
	};

	/// @brief The graphics options for effects.
	struct ParticleQuality
	{
		/// @brief Share of the authored particles, from above 0 to 1.
		float density { 1.0f };
		/// @brief Applied on top of the density to effects of other players.
		float foreignDensity { 1.0f };
	};

	/// @brief How much of an effect is simulated and drawn.
	struct ParticleDetail
	{
		/// @brief Share of the authored particles that is spawned.
		float density { 1.0f };
		/// @brief Share of the authored points along a trail that is drawn.
		float trailDetail { 1.0f };
		/// @brief False when the effect would only cover a few pixels.
		bool drawn { true };
	};

	namespace particle_lod
	{
		/// @brief An emitter with few particles is a shape (a ring, a core, three circling lights) and keeps them all.
		constexpr uint32 MinParticles = 3;

		/// @brief A drawn trail never has fewer points than this.
		constexpr uint32 MinTrailPoints = 4;

		/// @brief Gets for whom an effect matters.
		/// @param source Who caused it.
		/// @param onLocalPlayer Whether it happens to the player.
		[[nodiscard]] ParticleAudience GetAudience(EffectSource source, bool onLocalPlayer);

		/// @brief Gets the density the graphics options allow for an effect.
		[[nodiscard]] float GetOptionDensity(ParticleAudience audience, const ParticleQuality& quality);

		/// @brief Estimates how far an effect reaches from its centre at most.
		/// @details Taken from the authored values. The live box of an effect grows from nothing, which would make every
		///          burst look small in the moment it spawns its particles.
		/// @param parameters The effect.
		/// @return The radius in world units.
		[[nodiscard]] float EstimateReach(const ParticleSystemParameters& parameters);

		/// @brief Gets the detail of an effect by its size on the screen.
		/// @param reach Radius of the effect, see EstimateReach.
		/// @param distance Distance between the camera and the effect.
		/// @return The detail without regard to the graphics options.
		[[nodiscard]] ParticleDetail GetDetail(float reach, float distance);

		/// @brief Gets the density for one emitter of an effect.
		/// @details Raised where thinning out would break the emitter apart instead of making it lighter: with only a few
		///          particles, or with a stream like smoke, whose particles have to overlap.
		/// @param emitter The emitter.
		/// @param density Density of the whole effect.
		/// @return Density between the given one and 1.
		[[nodiscard]] float GetEmitterDensity(const EmitterParameters& emitter, float density);

		/// @brief Gets the number of particles a burst spawns.
		/// @param count The authored number.
		/// @param density Density of the emitter.
		[[nodiscard]] uint32 GetBurstCount(uint32 count, float density);

		/// @brief Gets the number of points a trail is drawn with.
		/// @param segments The authored number of points.
		/// @param trailDetail See ParticleDetail::trailDetail.
		[[nodiscard]] uint32 GetTrailPoints(uint32 segments, float trailDetail);
	}
}
