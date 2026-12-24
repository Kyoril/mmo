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
	params.trailInWorld = true;
	params.orbitAxis = OrbitAxis::PerParticle;
	params.offset = Vector3(0.35f, 1.05f, -0.5f);

	const EmitterParameters loaded = Load(Save(params));
	CHECK(loaded.renderMode == ParticleRenderMode::Trail);
	CHECK(loaded.trailDuration == Approx(0.7f));
	CHECK(loaded.trailSegments == 24);
	CHECK(loaded.glint == Approx(0.6f));
	CHECK(loaded.trailInWorld);
	CHECK(loaded.orbitAxis == OrbitAxis::PerParticle);
	CHECK(loaded.offset == params.offset);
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

// A projectile carries its particles along. Their ribbons mark its flight only when they stay in the world.
TEST_CASE("The trails of a moving emitter stay in the world when asked to", "[particle_render_modes]")
{
	for (const bool inWorld : { false, true })
	{
		EmitterParameters params = Threads();
		params.simulationSpace = SimulationSpace::Local;
		params.minVelocity = Vector3::Zero;
		params.maxVelocity = Vector3::Zero;
		params.trailInWorld = inWorld;

		Effect effect(params);
		for (int i = 0; i < 60; ++i)
		{
			effect.node->Translate(Vector3(0.0f, 0.0f, 0.5f), TransformSpace::World);
			effect.system->Update(0.05f);
		}

		// 10 units per second for the one second a trail reaches back.
		const AABB& bounds = effect.system->GetWorldBoundingBox(true);
		CHECK(bounds.max.z == Approx(30.0f).margin(0.05f));
		CHECK(bounds.max.z - bounds.min.z == Approx(inWorld ? 10.0f : 0.0f).margin(0.05f));

		// The emitter has arrived: the ribbon runs into it instead of staying behind.
		effect.Run(30);
		const AABB& arrived = effect.system->GetWorldBoundingBox(true);
		CHECK(arrived.max.z - arrived.min.z == Approx(0.0f).margin(0.05f));
	}
}

TEST_CASE("An emitter with an offset takes its orbit along", "[particle_render_modes]")
{
	for (const SimulationSpace space : { SimulationSpace::Local, SimulationSpace::World })
	{
		EmitterParameters params = Threads();
		params.simulationSpace = space;
		params.renderMode = ParticleRenderMode::BillboardFacing;
		params.shape = EmitterShape::Cylinder;
		params.shapeExtents = Vector3(0.5f, 0.0f, 0.0f);
		params.minVelocity = Vector3::Zero;
		params.maxVelocity = Vector3::Zero;
		params.minStartSize = params.maxStartSize = 0.0f;
		params.orbitalSpeed = 3.0f;
		params.offset = Vector3(4.0f, 1.5f, 0.0f);

		Effect effect(params);
		effect.Run(30);

		const AABB& bounds = effect.system->GetWorldBoundingBox(true);
		CHECK(bounds.min.x >= 3.3f);
		CHECK(bounds.max.x <= 4.7f);
		CHECK(bounds.min.y == Approx(1.5f).margin(0.05f));
	}
}

TEST_CASE("Particles circle the axis they are told to", "[particle_render_modes]")
{
	for (const OrbitAxis axis : { OrbitAxis::Up, OrbitAxis::Forward, OrbitAxis::PerParticle })
	{
		EmitterParameters params = Threads();
		params.simulationSpace = SimulationSpace::Local;
		params.shape = EmitterShape::Cylinder;
		params.shapeExtents = Vector3(1.0f, 0.0f, 0.0f);
		params.minVelocity = Vector3::Zero;
		params.maxVelocity = Vector3::Zero;
		params.maxParticles = 40;
		params.bursts.front().count = 40;
		params.orbitalSpeed = 2.0f;
		params.orbitAxis = axis;

		Effect effect(params);
		effect.Run(30);

		// The particles start flat on the ground. Only around Y they stay there. None of them leaves the ball.
		const AABB& bounds = effect.system->GetWorldBoundingBox(true);
		const float height = bounds.max.y - bounds.min.y;
		CHECK((height > 1.0f) == (axis != OrbitAxis::Up));
		CHECK(bounds.max.y < 1.2f);
	}
}

TEST_CASE("Fast circles stay round when frames are long", "[particle_render_modes]")
{
	// Half a turn per frame. Walked in one step, the particle would only ever be seen on the X axis.
	const float frame = 0.05f;
	EmitterParameters params = Threads();
	params.simulationSpace = SimulationSpace::Local;
	params.shape = EmitterShape::Point;
	params.minVelocity = params.maxVelocity = Vector3(20.0f, 0.0f, 0.0f);
	params.orbitalSpeed = 3.14159265f / frame;
	params.trailDuration = 0.2f;
	params.trailSegments = 64;

	Effect effect(params);
	effect.Run(8, frame);

	const AABB& bounds = effect.system->GetWorldBoundingBox(true);
	CHECK(bounds.max.z - bounds.min.z > 0.5f);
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

TEST_CASE("The normal of a particle points towards the viewer", "[particle_render_modes]")
{
	// The axes of a sprite that faces the camera, which looks along -Z.
	const Vector3 toCamera(0.0f, 0.0f, 5.0f);
	CHECK(GetParticleNormal(Vector3::UnitX, Vector3::UnitY, toCamera).IsNearlyEqual(Vector3::UnitZ));

	// A mirrored sprite has the same light on it.
	CHECK(GetParticleNormal(Vector3::UnitX, -Vector3::UnitY, toCamera).IsNearlyEqual(Vector3::UnitZ));

	// A sprite on the ground is lit from above.
	CHECK(GetParticleNormal(Vector3::UnitX, Vector3::UnitZ, Vector3(4.0f, 3.0f, 0.0f)).IsNearlyEqual(Vector3::UnitY));

	// A collapsed sprite still has a usable normal.
	CHECK(GetParticleNormal(Vector3::Zero, Vector3::Zero, toCamera).IsNearlyEqual(Vector3::UnitZ));
}
