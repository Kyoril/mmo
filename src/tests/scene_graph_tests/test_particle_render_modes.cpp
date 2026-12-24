// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "scene_graph/camera.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	std::vector<char> Save(const EmitterParameters& params)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		io::Writer writer(sink);
		ParticleEmitterSerializer().Serialize(params, writer);
		return buffer;
	}

	EmitterParameters Load(const std::vector<char>& buffer)
	{
		io::MemorySource source(buffer);
		io::Reader reader(source);
		EmitterParameters params;
		REQUIRE(ParticleEmitterSerializer().Deserialize(params, reader));
		return params;
	}

	/// Threads that fly along +X at 2 units per second and live longer than any test runs.
	EmitterParameters Threads()
	{
		EmitterParameters params;
		params.renderMode = ParticleRenderMode::Trail;
		params.trailDuration = 1.0f;
		params.trailSegments = 16;
		params.gravity = Vector3::Zero;
		params.minVelocity = Vector3(2.0f, 0.0f, 0.0f);
		params.maxVelocity = Vector3(2.0f, 0.0f, 0.0f);
		params.minLifetime = 100.0f;
		params.maxLifetime = 100.0f;
		params.minStartSize = 0.01f;
		params.maxStartSize = 0.01f;
		params.spawnRate = 0.0f;
		params.maxParticles = 1;
		params.bursts.push_back({ 0.0f, 1 });
		params.loop = false;
		return params;
	}

	/// Creates the null device. A base class, because the scene needs the device in its constructor.
	struct WithDevice
	{
		WithDevice()
		{
			EnsureNullDevice();
		}
	};

	struct Effect : WithDevice
	{
		Scene scene;
		SceneNode* node { nullptr };
		ParticleSystem* system { nullptr };

		explicit Effect(const EmitterParameters& params)
		{
			Camera* camera = scene.CreateCamera("RenderModeTestCamera");
			scene.GetRootSceneNode().CreateChildSceneNode()->AttachObject(*camera);

			node = scene.GetRootSceneNode().CreateChildSceneNode();
			system = scene.CreateParticleEmitter("RenderModeTest");
			REQUIRE(system != nullptr);
			system->SetParameters(params);
			node->AttachObject(*system);
			system->Play();
		}

		void Run(const int steps, const float step = 0.05f)
		{
			for (int i = 0; i < steps; ++i)
			{
				system->Update(step);
			}
		}
	};
}

TEST_CASE("Trail and splinter settings survive saving", "[particle_render_modes]")
{
	EmitterParameters params;
	params.renderMode = ParticleRenderMode::Trail;
	params.trailDuration = 0.7f;
	params.trailSegments = 24;
	params.glint = 0.6f;

	const EmitterParameters loaded = Load(Save(params));
	CHECK(loaded.renderMode == ParticleRenderMode::Trail);
	CHECK(loaded.trailDuration == Approx(0.7f));
	CHECK(loaded.trailSegments == 24);
	CHECK(loaded.glint == Approx(0.6f));
}

// Every effect in the game was saved without these settings. Opening and saving one must not change its file.
TEST_CASE("An effect without the new render modes is saved as before", "[particle_render_modes]")
{
	EmitterParameters params;
	params.renderMode = ParticleRenderMode::Stretched;
	const std::vector<char> before = Save(params);

	params.trailDuration = 3.0f;
	params.trailSegments = 40;
	params.glint = 1.0f;
	CHECK(Save(params) == before);
}

TEST_CASE("The bounds of a trail reach back to its end", "[particle_render_modes]")
{
	Effect effect(Threads());
	effect.Run(60);
	REQUIRE(effect.system->GetTotalParticleCount() == 1);

	const AABB& bounds = effect.system->GetWorldBoundingBox(true);
	CHECK(bounds.max.x - bounds.min.x == Approx(2.0f).margin(0.05f));
}

TEST_CASE("Trails follow their particles through death and rebirth", "[particle_render_modes]")
{
	EmitterParameters params = Threads();
	params.minLifetime = 0.2f;
	params.maxLifetime = 0.4f;
	params.spawnRate = 200.0f;
	params.maxParticles = 20;
	params.loop = true;

	Effect effect(params);
	effect.Run(400, 0.016f);

	// Slots that leak would run the pool dry and leave the effect without particles.
	CHECK(effect.system->GetTotalParticleCount() > 10);
	CHECK(effect.system->GetTotalParticleCount() <= 20);
}

TEST_CASE("Switching the render mode of a running effect starts it over", "[particle_render_modes]")
{
	EmitterParameters params = Threads();
	params.loop = true;
	params.spawnRate = 50.0f;
	params.maxParticles = 30;

	Effect effect(params);
	effect.Run(20);

	params.renderMode = ParticleRenderMode::Tumbling;
	effect.system->SetParameters(params);
	effect.Run(20);
	CHECK(effect.system->GetTotalParticleCount() > 0);

	params.renderMode = ParticleRenderMode::Trail;
	params.trailSegments = 32;
	effect.system->SetParameters(params);
	effect.Run(20);
	CHECK(effect.system->GetTotalParticleCount() > 0);
}

TEST_CASE("Particles of a cylinder start on its side", "[particle_render_modes]")
{
	EmitterParameters params;
	params.shape = EmitterShape::Cylinder;
	params.shapeExtents = Vector3(3.0f, 2.0f, 0.0f);
	params.gravity = Vector3::Zero;
	params.minVelocity = Vector3::Zero;
	params.maxVelocity = Vector3::Zero;
	params.minStartSize = 0.0f;
	params.maxStartSize = 0.0f;
	params.minLifetime = 100.0f;
	params.maxLifetime = 100.0f;
	params.spawnRate = 0.0f;
	params.maxParticles = 500;
	params.bursts.push_back({ 0.0f, 500 });
	params.loop = false;

	Effect effect(params);
	effect.Run(2);

	const AABB& bounds = effect.system->GetWorldBoundingBox(true);
	CHECK(bounds.min.x == Approx(-3.0f).margin(0.05f));
	CHECK(bounds.max.z == Approx(3.0f).margin(0.05f));
	CHECK(bounds.min.y >= 0.0f);
	CHECK(bounds.max.y == Approx(2.0f).margin(0.05f));
}

TEST_CASE("Trails stay within 16 bit indices", "[particle_render_modes]")
{
	for (const uint32 segments : { ParticleTrailPool::MinSegments, 16u, ParticleTrailPool::MaxSegments })
	{
		CHECK(ParticleRenderable::GetMaxTrails(segments) * segments * 2 <= 65536);
	}
	CHECK(ParticleRenderable::GetMaxTrails(ParticleTrailPool::MaxSegments) >= 500);
}
