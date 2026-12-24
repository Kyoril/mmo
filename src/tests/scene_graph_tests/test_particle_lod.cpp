// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_lod.h"

using namespace mmo;

namespace
{
	/// A cloud of many particles that fly apart, for which nothing speaks against fewer of them.
	EmitterParameters Cloud()
	{
		EmitterParameters params;
		params.minVelocity = params.maxVelocity = Vector3(3.0f, 0.0f, 0.0f);
		params.minLifetime = params.maxLifetime = 1.0f;
		params.minStartSize = params.maxStartSize = 0.05f;
		params.spawnRate = 40.0f;
		params.maxParticles = 100;
		return params;
	}

	/// One flat particle that grows from one to fourteen metres.
	EmitterParameters HangingFront()
	{
		EmitterParameters params = Cloud();
		params.minVelocity = params.maxVelocity = Vector3::Zero;
		params.minStartSize = params.maxStartSize = 1.0f;
		params.sizeOverLife = FloatCurve(1.0f, 14.0f);
		return params;
	}
}

TEST_CASE("The options never thin out effects that players dodge", "[particle_lod]")
{
	const ParticleQuality lowest { 0.1f, 0.1f };

	CHECK(particle_lod::GetAudience(EffectSource::Creature, false) == ParticleAudience::Essential);
	CHECK(particle_lod::GetAudience(EffectSource::Creature, true) == ParticleAudience::Essential);
	CHECK(particle_lod::GetOptionDensity(ParticleAudience::Essential, lowest) == 1.0f);
}

TEST_CASE("What other players cast on the player counts as the player's own", "[particle_lod]")
{
	const ParticleQuality quality { 0.8f, 0.5f };

	CHECK(particle_lod::GetAudience(EffectSource::LocalPlayer, false) == ParticleAudience::Own);
	CHECK(particle_lod::GetAudience(EffectSource::OtherPlayer, true) == ParticleAudience::Own);
	CHECK(particle_lod::GetAudience(EffectSource::OtherPlayer, false) == ParticleAudience::Foreign);
	CHECK(particle_lod::GetAudience(EffectSource::Unknown, false) == ParticleAudience::World);

	CHECK(particle_lod::GetOptionDensity(ParticleAudience::Own, quality) == Approx(0.8f));
	CHECK(particle_lod::GetOptionDensity(ParticleAudience::Foreign, quality) == Approx(0.4f));
}

TEST_CASE("Distance thins out effects, but not around the player", "[particle_lod]")
{
	// The camera is at most some 15 metres away from the player.
	for (const float reach : { 0.2f, 2.0f, 20.0f })
	{
		CHECK(particle_lod::GetDetail(reach, 15.0f).density == 1.0f);
		CHECK(particle_lod::GetDetail(reach, 15.0f).drawn);
	}

	float last = 1.0f;
	for (const float distance : { 25.0f, 40.0f, 60.0f, 100.0f })
	{
		const ParticleDetail detail = particle_lod::GetDetail(2.0f, distance);
		CHECK(detail.density <= last);
		CHECK(detail.density >= 0.25f);
		CHECK(detail.drawn);
		last = detail.density;
	}
	CHECK(last == Approx(0.25f));

	// A glittering object at the horizon is less than a pixel, a burning village is not.
	CHECK_FALSE(particle_lod::GetDetail(0.3f, 200.0f).drawn);
	CHECK(particle_lod::GetDetail(10.0f, 200.0f).drawn);
}

TEST_CASE("An emitter with few particles keeps its shape", "[particle_lod]")
{
	EmitterParameters ring = Cloud();
	ring.spawnRate = 0.0f;
	ring.bursts.push_back({ 0.0f, 1 });
	CHECK(particle_lod::GetEmitterDensity(ring, 0.1f) == 1.0f);

	CHECK(particle_lod::GetBurstCount(1, 0.1f) == 1);
	CHECK(particle_lod::GetBurstCount(3, 0.1f) == 3);
	CHECK(particle_lod::GetBurstCount(40, 0.1f) == 4);
	CHECK(particle_lod::GetBurstCount(40, 1.0f) == 40);

	CHECK(particle_lod::GetEmitterDensity(Cloud(), 0.4f) == Approx(0.4f));
	CHECK(particle_lod::GetEmitterDensity(Cloud(), 0.01f) * 40.0f >= Approx(3.0f));
}

// Smoke is a row of large, overlapping clouds. With gaps between them it falls apart into single puffs.
TEST_CASE("A stream of smoke stays closed", "[particle_lod]")
{
	EmitterParameters smoke = Cloud();
	smoke.minVelocity = smoke.maxVelocity = Vector3(0.0f, 1.0f, 0.0f);
	smoke.minStartSize = smoke.maxStartSize = 0.5f;
	smoke.minLifetime = smoke.maxLifetime = 6.0f;
	smoke.spawnRate = 10.0f;

	const float density = particle_lod::GetEmitterDensity(smoke, 0.1f);
	CHECK(density < 1.0f);
	CHECK(1.0f / (smoke.spawnRate * density) <= 0.5f * 0.5f);
}

TEST_CASE("Trails lose points, but never their shape", "[particle_lod]")
{
	CHECK(particle_lod::GetTrailPoints(32, 1.0f) == 32);
	CHECK(particle_lod::GetTrailPoints(32, 0.25f) == 8);
	CHECK(particle_lod::GetTrailPoints(8, 0.1f) == 4);
	CHECK(particle_lod::GetTrailPoints(3, 0.1f) == 3);
}

TEST_CASE("The reach of an effect covers its flight", "[particle_lod]")
{
	ParticleSystemParameters parameters;
	parameters.emitters = { Cloud() };
	CHECK(particle_lod::EstimateReach(parameters) == Approx(3.025f).margin(0.01f));

	// Braked particles do not get as far.
	parameters.emitters.front().drag = 3.0f;
	CHECK(particle_lod::EstimateReach(parameters) < 1.1f);

	// A front on the ground starts small and stays in its place.
	parameters.emitters = { HangingFront() };
	CHECK(particle_lod::EstimateReach(parameters) == Approx(7.0f));
}
