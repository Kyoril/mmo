// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "particle_lod.h"

#include "particle_emitter.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace particle_lod
	{
		namespace
		{
			/// Radius divided by distance from which an effect is shown in full.
			constexpr float FullSize = 0.1f;

			/// Radius divided by distance below which an effect has the lowest detail.
			constexpr float LowSize = 0.033f;

			/// The detail treats every effect as if its radius was in this range. So all of them are shown in full up to
			/// 20 metres, further than the camera is from the player, and even the largest has the lowest detail at 150.
			constexpr float MinDetailReach = 2.0f;
			constexpr float MaxDetailReach = 5.0f;

			/// Radius divided by distance below which an effect is not drawn. About four pixels on a 1080p screen.
			constexpr float GoneSize = 0.004f;

			/// Share of the particles and trail points that is left at the lowest detail.
			constexpr float LowDetail = 0.25f;

			/// Nothing authored reaches further. Speeds without drag would otherwise add up to absurd values.
			constexpr float MaxReach = 20.0f;

			/// Neighbours in a stream may lie this share of their size apart.
			constexpr float MaxStreamGap = 0.35f;

			/// @brief Gets how far a particle flies when it starts with the given speed.
			float GetFlight(const float speed, const float lifetime, const float drag)
			{
				if (drag > 1e-3f)
				{
					return speed * (1.0f - std::exp(-drag * lifetime)) / drag;
				}

				return speed * lifetime;
			}

			float GetShapeReach(const EmitterParameters& emitter)
			{
				const Vector3& extents = emitter.shapeExtents;
				switch (emitter.shape)
				{
				case EmitterShape::Sphere:
					return extents.x;
				case EmitterShape::Box:
					return extents.GetLength() * 0.5f;
				case EmitterShape::Cone:
					return std::sqrt(extents.y * extents.y + extents.z * extents.z);
				case EmitterShape::Cylinder:
					return std::sqrt(extents.x * extents.x + extents.y * extents.y);
				default:
					return 0.0f;
				}
			}

			/// The largest factor of a curve. One without keys has none.
			float GetGrowth(const FloatCurve& curve)
			{
				float growth = curve.IsEmpty() ? 1.0f : 0.0f;
				for (const FloatKey& key : curve.GetKeys())
				{
					growth = std::max(growth, key.value);
				}

				return growth;
			}

			float GetMaxSpeed(const EmitterParameters& emitter)
			{
				return std::max(emitter.minVelocity.GetLength(), emitter.maxVelocity.GetLength()) + std::max(0.0f, emitter.maxStartSpeed);
			}
		}

		ParticleAudience GetAudience(const EffectSource source, const bool onLocalPlayer)
		{
			switch (source)
			{
			case EffectSource::Creature:
				return ParticleAudience::Essential;
			case EffectSource::LocalPlayer:
				return ParticleAudience::Own;
			case EffectSource::OtherPlayer:
				return onLocalPlayer ? ParticleAudience::Own : ParticleAudience::Foreign;
			default:
				return onLocalPlayer ? ParticleAudience::Own : ParticleAudience::World;
			}
		}

		float GetOptionDensity(const ParticleAudience audience, const ParticleQuality& quality)
		{
			switch (audience)
			{
			case ParticleAudience::Essential:
				return 1.0f;
			case ParticleAudience::Foreign:
				return std::clamp(quality.density * quality.foreignDensity, 0.0f, 1.0f);
			default:
				return std::clamp(quality.density, 0.0f, 1.0f);
			}
		}

		float EstimateReach(const ParticleSystemParameters& parameters)
		{
			float reach = 0.0f;
			for (const EmitterParameters& emitter : parameters.emitters)
			{
				if (!emitter.enabled)
				{
					continue;
				}

				const float size = std::max(emitter.minStartSize, emitter.maxStartSize) * GetGrowth(emitter.sizeOverLife) * 0.5f;
				reach = std::max(reach, emitter.offset.GetLength() + GetShapeReach(emitter) + size
					+ GetFlight(GetMaxSpeed(emitter), emitter.maxLifetime, emitter.drag));
			}

			return std::min(reach, MaxReach);
		}

		ParticleDetail GetDetail(const float reach, const float distance)
		{
			ParticleDetail detail;
			if (distance <= reach)
			{
				return detail;
			}

			const float size = std::clamp(reach, MinDetailReach, MaxDetailReach) / distance;
			const float share = std::clamp((size - LowSize) / (FullSize - LowSize), 0.0f, 1.0f);
			detail.density = LowDetail + (1.0f - LowDetail) * share;
			detail.trailDetail = detail.density;
			detail.drawn = reach / distance >= GoneSize;
			return detail;
		}

		float GetEmitterDensity(const EmitterParameters& emitter, const float density)
		{
			float result = std::clamp(density, 0.0f, 1.0f);

			const float lifetime = std::max(0.0f, (emitter.minLifetime + emitter.maxLifetime) * 0.5f);
			const float spawning = emitter.loop ? lifetime : std::min(lifetime, emitter.duration);
			uint32 burst = 0;
			for (const EmitterBurst& candidate : emitter.bursts)
			{
				burst = std::max(burst, candidate.count);
			}

			const float alive = std::min(static_cast<float>(emitter.maxParticles),
				emitter.spawnRate * spawning + static_cast<float>(burst));
			if (alive <= static_cast<float>(MinParticles))
			{
				return 1.0f;
			}
			result = std::max(result, static_cast<float>(MinParticles) / alive);

			// Distance between two particles in a row, compared with the largest gap that still looks like one body.
			if (emitter.spawnRate > 0.0f && emitter.renderMode == ParticleRenderMode::BillboardFacing)
			{
				const float speed = (emitter.minVelocity.GetLength() + emitter.maxVelocity.GetLength()) * 0.5f
					+ std::max(0.0f, (emitter.minStartSpeed + emitter.maxStartSpeed) * 0.5f);
				const float gap = speed / emitter.spawnRate;
				const float allowed = MaxStreamGap * (emitter.minStartSize + emitter.maxStartSize) * 0.5f;
				if (allowed > 0.0f && gap < allowed)
				{
					result = std::max(result, gap / allowed);
				}
			}

			return std::min(result, 1.0f);
		}

		uint32 GetBurstCount(const uint32 count, const float density)
		{
			const auto wanted = static_cast<uint32>(std::ceil(static_cast<float>(count) * std::clamp(density, 0.0f, 1.0f) - 1e-3f));
			return std::clamp(wanted, std::min(count, MinParticles), count);
		}

		uint32 GetTrailPoints(const uint32 segments, const float trailDetail)
		{
			const auto wanted = static_cast<uint32>(std::lround(static_cast<float>(segments) * std::clamp(trailDetail, 0.0f, 1.0f)));
			return std::clamp(wanted, std::min(segments, MinTrailPoints), segments);
		}
	}
}
