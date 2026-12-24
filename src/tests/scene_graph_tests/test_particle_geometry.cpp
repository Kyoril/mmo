// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"
#include "scene_graph/camera.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_geometry.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/ribbon_trail.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <array>
#include <cmath>
#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	/// Particles that hang in the air and never die.
	EmitterParameters HangingParticles(const uint32 count)
	{
		EmitterParameters params;
		params.gravity = Vector3::Zero;
		params.minVelocity = params.maxVelocity = Vector3::Zero;
		params.minLifetime = params.maxLifetime = 1000.0f;
		params.spawnRate = 0.0f;
		params.maxParticles = count;
		params.bursts.push_back({ 0.0f, count });

		// The default material is a file of the game data, and without a material nothing is drawn.
		params.materialName = "test/particle_geometry/Particle.hmat";
		MaterialManager::Get().CreateManual(params.materialName);
		return params;
	}

	/// A camera at the origin that looks along -Z, with one effect in front of it and one behind.
	struct TwoEffects
	{
		GraphicsDevice& device { EnsureNullDevice() };
		Scene scene;
		Camera* camera { nullptr };
		ParticleSystem* front { nullptr };
		ParticleSystem* back { nullptr };

		explicit TwoEffects(const EmitterParameters& params)
		{
			camera = scene.CreateCamera("GeometryTestCamera");
			scene.GetRootSceneNode().CreateChildSceneNode()->AttachObject(*camera);
			front = Add("Front", params, -10.0f);
			back = Add("Back", params, 10.0f);
		}

		ParticleSystem* Add(const String& name, const EmitterParameters& params, const float z)
		{
			ParticleSystem* system = scene.CreateParticleEmitter(name);
			system->SetParameters(params);
			SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode();
			node->SetPosition(Vector3(0.0f, 0.0f, z));
			node->AttachObject(*system);
			system->Play();
			return system;
		}
	};

	/// Counts what a function adds to a render queue.
	template <typename Function>
	size_t CountQueued(Function&& fill)
	{
		size_t count = 0;
		RenderQueue queue;
		const scoped_connection connection{ queue.renderableQueued.connect(
			[&count](Renderable&, uint8, uint16, RenderQueue&)
			{
				++count;
				return true;
			}) };
		fill(queue);
		return count;
	}

	size_t CountDrawn(ParticleSystem& system)
	{
		return CountQueued([&system](RenderQueue& queue) { system.Queue(queue); });
	}
}

TEST_CASE("A billboard faces the camera", "[particle_geometry]")
{
	ParticleView view;
	view.position = Vector3(0.0f, 0.0f, 5.0f);

	ParticleQuad quad {};
	quad.position = Vector3(1.0f, 2.0f, 0.0f);
	quad.halfSize = 0.5f;
	quad.color = 0x80ff4020;
	quad.sprite = 6;
	ParticleQuadStyle style {};
	style.renderMode = static_cast<uint32>(ParticleRenderMode::BillboardFacing);
	style.spriteColumns = 4;
	style.spriteRows = 2;

	std::array<ParticleVertex, 4> vertices {};
	WriteQuadVertices(quad, style, view, vertices.data());
	CHECK(vertices[0].pos.IsNearlyEqual(Vector3(0.5f, 1.5f, 0.0f)));
	CHECK(vertices[2].pos.IsNearlyEqual(Vector3(1.5f, 2.5f, 0.0f)));
	CHECK(vertices[0].normal.IsNearlyEqual(GetParticleNormal(Vector3::UnitX, Vector3::UnitY, view.position - quad.position)));
	CHECK(vertices[0].color == quad.color);

	// The seventh frame is the third one in the second row.
	CHECK(vertices[3].uv[0] == Approx(0.5f));
	CHECK(vertices[3].uv[1] == Approx(0.5f));
	CHECK(vertices[1].uv[0] == Approx(0.75f));
	CHECK(vertices[1].uv[1] == Approx(1.0f));
}

TEST_CASE("A stretched particle lies along its flight", "[particle_geometry]")
{
	ParticleView view;
	view.position = Vector3(0.0f, 0.0f, 5.0f);

	ParticleQuad quad {};
	quad.halfSize = 0.1f;
	quad.velocity = Vector3(4.0f, 0.0f, 0.0f);
	ParticleQuadStyle style {};
	style.renderMode = static_cast<uint32>(ParticleRenderMode::Stretched);
	style.lengthScale = 5.0f;

	std::array<ParticleVertex, 4> vertices {};
	WriteQuadVertices(quad, style, view, vertices.data());
	CHECK((vertices[3].pos - vertices[0].pos).IsNearlyEqual(Vector3(1.0f, 0.0f, 0.0f)));
	CHECK((vertices[1].pos - vertices[0].pos).GetLength() == Approx(0.2f));
}

TEST_CASE("A trail is pointed at both ends and never breaks", "[particle_geometry]")
{
	ParticleView view;
	view.position = Vector3(0.0f, 0.0f, 5.0f);

	ParticleTrail trail {};
	trail.color = 0x00ffffff;
	trail.alpha = 1.0f;
	trail.halfSize = 0.2f;
	trail.fill = 1.0f;
	trail.firstPoint = 2;
	trail.pointCount = 9;

	for (const Vector3& direction : { Vector3::UnitX, Vector3::UnitZ, Vector3::Zero })
	{
		// Across the view, straight at the camera, and all points in one place.
		std::vector<ParticleTrailPoint> points(trail.firstPoint + trail.pointCount);
		for (uint32 i = 0; i < trail.pointCount; ++i)
		{
			points[trail.firstPoint + i].position = direction * (static_cast<float>(i) * -0.1f);
		}

		std::vector<float> widths;
		for (uint32 i = 0; i < trail.pointCount; ++i)
		{
			std::array<ParticleVertex, 2> vertices {};
			WriteTrailVertices(trail, points.data(), i, view, vertices.data());
			widths.push_back((vertices[1].pos - vertices[0].pos).GetLength());
			CHECK(std::isfinite(vertices[0].pos.x + vertices[0].pos.y + vertices[0].pos.z));
			CHECK(std::isfinite(vertices[0].tangent.x + vertices[0].tangent.y + vertices[0].tangent.z));
		}

		if (direction == Vector3::UnitX)
		{
			CHECK(widths.front() < 0.05f);
			CHECK(widths.back() < 0.05f);
			CHECK(widths[3] > 0.3f);
		}
	}
}

TEST_CASE("Only effects in view get vertices", "[particle_geometry]")
{
	TwoEffects effects(HangingParticles(7));
	for (int i = 0; i < 5; ++i)
	{
		effects.scene.UpdateParticles(0.02f);
	}

	CHECK(CountDrawn(*effects.front) == 1);
	CHECK(CountDrawn(*effects.back) == 0);

	effects.front->SetVisible(false);
	effects.scene.UpdateParticles(0.02f);
	CHECK(CountDrawn(*effects.front) == 0);
}

// The scene draws its effects itself. Found by way of their nodes as well, every effect used to be drawn twice.
TEST_CASE("The node of an effect does not draw it a second time", "[particle_geometry]")
{
	TwoEffects effects(HangingParticles(7));
	effects.scene.UpdateParticles(0.02f);
	effects.scene.UpdateParticles(0.02f);

	CHECK(CountQueued([&effects](RenderQueue& queue) { effects.front->PopulateRenderQueue(queue); }) == 0);
}

TEST_CASE("Effects out of view are simulated in steps and lose no time", "[particle_geometry]")
{
	EmitterParameters params = HangingParticles(100);
	params.bursts.clear();
	params.spawnRate = 20.0f;

	TwoEffects effects(params);
	effects.scene.UpdateParticles(0.02f);

	// Three frames that only add up.
	const size_t before = effects.back->GetTotalParticleCount();
	for (int i = 0; i < 3; ++i)
	{
		effects.scene.UpdateParticles(0.02f);
	}
	CHECK(effects.back->GetTotalParticleCount() == before);
	CHECK(effects.back->GetDeferredTime() == Approx(0.06f));

	for (int i = 0; i < 96; ++i)
	{
		effects.scene.UpdateParticles(0.02f);
	}
	CHECK(effects.front->GetTotalParticleCount() >= 38);
	CHECK(std::abs(static_cast<int>(effects.front->GetTotalParticleCount()) - static_cast<int>(effects.back->GetTotalParticleCount())) <= 3);
}

// Out of view time passes in steps of a tenth of a second, and a flash is active for less than that.
TEST_CASE("A short flash out of view is not skipped", "[particle_geometry]")
{
	for (const float delay : { 0.03f, 0.07f, 0.11f, 0.15f, 0.19f, 0.23f, 0.27f, 0.31f })
	{
		EmitterParameters params = HangingParticles(5);
		params.loop = false;
		params.duration = 0.02f;
		params.startDelay = delay;

		TwoEffects effects(params);
		for (int i = 0; i < 30; ++i)
		{
			effects.scene.UpdateParticles(0.02f);
		}
		CHECK(effects.front->GetTotalParticleCount() == 5);
		CHECK(effects.back->GetTotalParticleCount() == 5);
	}
}

TEST_CASE("Bursts of a loop come once per cycle", "[particle_geometry]")
{
	EmitterParameters params = HangingParticles(100);
	params.loop = true;
	params.duration = 0.5f;
	params.bursts = { { 0.0f, 3 }, { 0.49f, 4 } };

	TwoEffects effects(params);
	for (int i = 0; i < 70; ++i)
	{
		effects.scene.UpdateParticles(0.02f);
	}

	// 1.4 seconds: three starts and two ends of a cycle.
	CHECK(effects.front->GetTotalParticleCount() == 17);
	CHECK(effects.back->GetTotalParticleCount() == 17);
}

TEST_CASE("The box of long particles covers their length", "[particle_geometry]")
{
	EmitterParameters params = HangingParticles(1);
	params.renderMode = ParticleRenderMode::Stretched;
	params.minStartSize = params.maxStartSize = 0.4f;
	params.lengthScale = 5.0f;

	TwoEffects effects(params);
	effects.scene.UpdateParticles(0.02f);
	CHECK(effects.front->GetWorldBoundingBox(true).max.y >= Approx(1.0f));
}

// The blade of a warrior far from the origin: its trail is culled by this box.
TEST_CASE("The box of a ribbon trail lies where the ribbon is", "[particle_geometry]")
{
	TwoEffects effects(HangingParticles(1));
	RibbonTrail* trail = effects.scene.CreateRibbonTrail("Blade");
	RibbonTrailParameters params;
	params.segmentInterval = 0.0f;
	params.segmentLifetime = 1000.0f;
	trail->SetParameters(params);

	const Vector3 place(1000.0f, 50.0f, 2000.0f);
	SceneNode* node = effects.scene.GetRootSceneNode().CreateChildSceneNode();
	node->SetPosition(place);
	node->AttachObject(*trail);
	trail->Play();
	for (int i = 1; i <= 4; ++i)
	{
		node->SetPosition(place + Vector3(static_cast<float>(i), 0.0f, 0.0f));
		trail->Update();
	}

	const AABB& bounds = trail->GetWorldBoundingBox(true);
	CHECK((bounds.GetCenter() - place).GetLength() < 5.0f);
	CHECK(bounds.max.x > place.x + 1.0f);
}

TEST_CASE("The options decide how many particles are spawned", "[particle_geometry]")
{
	EmitterParameters params = HangingParticles(100);
	params.minVelocity = params.maxVelocity = Vector3(0.0f, 0.1f, 0.0f);
	params.minStartSize = params.maxStartSize = 0.01f;

	for (const ParticleAudience audience : { ParticleAudience::Own, ParticleAudience::Foreign, ParticleAudience::Essential })
	{
		TwoEffects effects(params);
		effects.scene.SetParticleQuality({ 0.8f, 0.5f });
		effects.front->SetAudience(audience);
		effects.scene.UpdateParticles(0.02f);
		effects.scene.UpdateParticles(0.02f);

		const size_t expected = audience == ParticleAudience::Own ? 80 : audience == ParticleAudience::Foreign ? 40 : 100;
		CHECK(effects.front->GetTotalParticleCount() == expected);
	}
}
