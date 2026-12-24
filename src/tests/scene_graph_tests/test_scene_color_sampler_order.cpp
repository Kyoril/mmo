// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <memory>
#include <string_view>
#include <vector>

#include "graphics/global_shader_parameters.h"
#include "graphics/material.h"
#include "graphics/material_instance.h"
#include "scene_graph/camera.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/renderable.h"

using namespace mmo;

namespace
{
	/// Stand-in for compiled shader code: arbitrary bytes, optionally with the scene colour
	/// texture's name in them, as a compiled shader keeps it in its resource table.
	std::vector<uint8> MakeShaderCode(const bool declaresSceneColor)
	{
		std::vector<uint8> code{ 0x44, 0x58, 0x42, 0x43, 0x00, 0x01, 0x00, 0xff };
		if (declaresSceneColor)
		{
			const std::string_view name = kSceneColorTextureName;
			code.insert(code.end(), name.begin(), name.end());
		}
		code.push_back(0x00);
		code.push_back(0x7f);
		return code;
	}

	std::shared_ptr<Material> MakeMaterial(const std::string_view name, const bool samplesSceneColor)
	{
		auto material = std::make_shared<Material>(name);
		std::vector<uint8> code = MakeShaderCode(samplesSceneColor);
		material->SetPixelShaderCode(PixelShaderType::Forward, code);
		return material;
	}

	class TestRenderable final : public Renderable
	{
	public:
		explicit TestRenderable(MaterialPtr material, const float squaredViewDepth = 0.0f)
			: m_material(std::move(material))
			, m_squaredViewDepth(squaredViewDepth)
		{
		}

		void PrepareRenderOperation(RenderOperation&) override {}

		[[nodiscard]] const Matrix4& GetWorldTransform() const override { return Matrix4::Identity; }

		[[nodiscard]] float GetSquaredViewDepth(const Camera&) const override { return m_squaredViewDepth; }

		[[nodiscard]] MaterialPtr GetMaterial() const override { return m_material; }

	private:
		MaterialPtr m_material;
		float m_squaredViewDepth;
	};

	/// Records the order in which a collection hands out its renderables.
	class RecordingVisitor final : public QueuedRenderableVisitor
	{
	public:
		void Visit(RenderablePass&) override {}

		bool Visit(const Pass&) override { return true; }

		void Visit(Renderable& renderable, uint32) override { visited.push_back(&renderable); }

		std::vector<Renderable*> visited;
	};

	/// The renderables of a group in the order Scene::RenderQueueGroupObjects draws them.
	std::vector<Renderable*> DrawOrder(RenderQueueGroup& group)
	{
		RecordingVisitor visitor;
		group.GetSceneColorSamplers().AcceptVisitor(visitor);
		for (const auto& [priority, priorityGroup] : group)
		{
			priorityGroup->GetSolids().AcceptVisitor(visitor);
		}

		return visitor.visited;
	}
}

TEST_CASE("A material knows from its forward shader whether it samples the scene colour", "[material][water]")
{
	CHECK(MakeMaterial("Water", true)->SamplesSceneColor());
	CHECK_FALSE(MakeMaterial("Glow", false)->SamplesSceneColor());

	SECTION("only the forward shader counts")
	{
		const auto material = std::make_shared<Material>("ShadowOnly");
		std::vector<uint8> code = MakeShaderCode(true);
		material->SetPixelShaderCode(PixelShaderType::ShadowMap, code);
		CHECK_FALSE(material->SamplesSceneColor());
	}

	SECTION("a new forward shader replaces the answer")
	{
		const auto material = MakeMaterial("Recompiled", true);
		std::vector<uint8> code = MakeShaderCode(false);
		material->SetPixelShaderCode(PixelShaderType::Forward, code);
		CHECK_FALSE(material->SamplesSceneColor());
	}

	SECTION("an instance answers for its parent")
	{
		const auto instance = std::make_shared<MaterialInstance>("WaterInstance", MakeMaterial("Water", true));
		CHECK(instance->SamplesSceneColor());
	}
}

TEST_CASE("Scene colour samplers are drawn before everything else in the transparent group", "[render_queue][water]")
{
	// Particle emitters queue with priority 0, terrain water with the default priority 100, so the
	// priorities alone would draw the water last, over the particles in front of it.
	TestRenderable particle{ MakeMaterial("Glow", false) };
	TestRenderable water{ MakeMaterial("Water", true) };
	TestRenderable glass{ MakeMaterial("Glass", false) };

	RenderQueue queue;
	queue.AddRenderable(particle, RenderQueueGroupId::Transparent, 0);
	queue.AddRenderable(water, RenderQueueGroupId::Transparent, 100);
	queue.AddRenderable(glass, RenderQueueGroupId::Transparent, 100);

	RenderQueueGroup* group = queue.GetQueueGroup(RenderQueueGroupId::Transparent);
	REQUIRE(group != nullptr);

	const std::vector<Renderable*> order = DrawOrder(*group);
	REQUIRE(order.size() == 3);
	CHECK(order[0] == &water);
	CHECK(order[1] == &particle);
	CHECK(order[2] == &glass);

	SECTION("clearing the queue forgets them")
	{
		queue.Clear();
		CHECK(DrawOrder(*group).empty());
	}
}

TEST_CASE("Other groups keep their priority order for scene colour samplers", "[render_queue][water]")
{
	TestRenderable first{ MakeMaterial("Glow", false) };
	TestRenderable water{ MakeMaterial("Water", true) };

	RenderQueue queue;
	queue.AddRenderable(first, RenderQueueGroupId::Overlay, 0);
	queue.AddRenderable(water, RenderQueueGroupId::Overlay, 100);

	RenderQueueGroup* group = queue.GetQueueGroup(RenderQueueGroupId::Overlay);
	REQUIRE(group != nullptr);
	CHECK(group->GetSceneColorSamplers().GetRenderableCount() == 0);

	const std::vector<Renderable*> order = DrawOrder(*group);
	REQUIRE(order.size() == 2);
	CHECK(order[0] == &first);
	CHECK(order[1] == &water);
}

TEST_CASE("Transparent effects are drawn from far to near, each with its layers in order", "[render_queue]")
{
	// Every layer has a material of its own, like the halo, the smoke and the threads of a spell effect. Their
	// addresses say nothing about the order in which they belong on top of each other.
	std::vector<std::unique_ptr<TestRenderable>> nearEffect;
	std::vector<std::unique_ptr<TestRenderable>> farEffect;
	RenderQueue queue;
	for (int layer = 0; layer < 8; ++layer)
	{
		nearEffect.push_back(std::make_unique<TestRenderable>(MakeMaterial("Near", false), 4.0f));
		queue.AddRenderable(*nearEffect.back(), RenderQueueGroupId::Transparent, 0);
	}
	for (int layer = 0; layer < 8; ++layer)
	{
		farEffect.insert(farEffect.begin() + (layer / 2), std::make_unique<TestRenderable>(MakeMaterial("Far", false), 900.0f));
	}
	for (const auto& layer : farEffect)
	{
		queue.AddRenderable(*layer, RenderQueueGroupId::Transparent, 0);
	}

	RenderQueueGroup* group = queue.GetQueueGroup(RenderQueueGroupId::Transparent);
	REQUIRE(group != nullptr);

	queue.SortByMaterial();
	group->SortByDepth(Camera("Viewer"));

	std::vector<Renderable*> expected;
	for (const auto& layer : farEffect)
	{
		expected.push_back(layer.get());
	}
	for (const auto& layer : nearEffect)
	{
		expected.push_back(layer.get());
	}
	CHECK(DrawOrder(*group) == expected);
}
