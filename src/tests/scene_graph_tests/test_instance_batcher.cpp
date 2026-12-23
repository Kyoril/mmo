// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"

#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "scene_graph/instance_batcher.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/renderable.h"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	MaterialPtr MakeBatchMaterial(const std::string_view name, const bool withInstancedShader = true)
	{
		auto material = std::make_shared<Material>(name);
		if (withInstancedShader)
		{
			const uint8 code[4] = {};
			material->GetVertexShader(VertexShaderType::Instanced) = test::EnsureNullDevice().CreateShader(ShaderType::VertexShader, code, sizeof(code));
		}
		return material;
	}

	/// A static mesh stand-in: draws one shared geometry at one place.
	class MeshRenderable final : public Renderable
	{
	public:
		MeshRenderable(const void* geometry, MaterialPtr material, const float x, const Vector3& scale = Vector3::UnitScale, const bool castsShadows = true)
			: m_geometry(geometry)
			, m_material(std::move(material))
			, m_castsShadows(castsShadows)
		{
			m_transform.MakeTransform(Vector3(x, 0.0f, 0.0f), scale, Quaternion::Identity);
		}

		void PrepareRenderOperation(RenderOperation&) override {}

		[[nodiscard]] const Matrix4& GetWorldTransform() const override { return m_transform; }

		[[nodiscard]] float GetSquaredViewDepth(const Camera&) const override { return 0.0f; }

		[[nodiscard]] MaterialPtr GetMaterial() const override { return m_material; }

		[[nodiscard]] bool GetCastsShadows() const override { return m_castsShadows; }

		[[nodiscard]] const void* GetInstancingGeometry() const override { return m_geometry; }

		void AppendInstances(std::vector<MeshInstanceData>& instances) const override { instances.emplace_back().worldMatrix = m_transform; }

	private:
		const void* m_geometry;
		MaterialPtr m_material;
		bool m_castsShadows;
		Matrix4 m_transform;
	};

	const int s_fence = 0;
	const int s_crate = 0;
}

TEST_CASE("Neighbours with equal geometry and material become one instanced draw", "[instance_batcher]")
{
	const MaterialPtr wood = MakeBatchMaterial("Wood");
	MeshRenderable a{ &s_fence, wood, 1.0f };
	MeshRenderable b{ &s_fence, wood, 2.0f };
	MeshRenderable c{ &s_crate, wood, 3.0f };

	InstanceBatcher batcher;
	batcher.Build({ &a, &b, &c });

	REQUIRE(batcher.GetRuns().size() == 2);
	CHECK(batcher.GetRuns()[0].IsInstanced());
	CHECK(batcher.GetRuns()[0].first == 0);
	CHECK(batcher.GetRuns()[0].count == 2);
	CHECK(batcher.GetRuns()[0].instanceCount == 2);
	CHECK_FALSE(batcher.GetRuns()[1].IsInstanced());
	CHECK(batcher.GetRuns()[1].first == 2);

	// The instances are the world transforms, in draw order
	REQUIRE(batcher.GetInstances().size() == 2);
	CHECK(batcher.GetInstances()[0].worldMatrix == a.GetWorldTransform());
	CHECK(batcher.GetInstances()[1].worldMatrix == b.GetWorldTransform());

	SECTION("the next build starts over")
	{
		batcher.Build({ &c });
		REQUIRE(batcher.GetRuns().size() == 1);
		CHECK(batcher.GetInstances().empty());
	}
}

TEST_CASE("Each instanced draw starts after the instances of the previous one", "[instance_batcher]")
{
	const MaterialPtr wood = MakeBatchMaterial("Wood");
	MeshRenderable a{ &s_fence, wood, 1.0f };
	MeshRenderable b{ &s_fence, wood, 2.0f };
	const MaterialPtr stone = MakeBatchMaterial("Stone");
	MeshRenderable c{ &s_fence, stone, 3.0f };
	MeshRenderable d{ &s_fence, stone, 4.0f };

	InstanceBatcher batcher;
	batcher.Build({ &a, &b, &c, &d });

	REQUIRE(batcher.GetRuns().size() == 2);
	CHECK(batcher.GetRuns()[0].instanceStart == 0);
	CHECK(batcher.GetRuns()[1].instanceStart == 2);
	CHECK(batcher.GetRuns()[1].instanceCount == 2);
}

TEST_CASE("Renderables that need a draw of their own are not merged", "[instance_batcher]")
{
	const MaterialPtr wood = MakeBatchMaterial("Wood");
	InstanceBatcher batcher;

	SECTION("no shared geometry (skinned, translucent)")
	{
		MeshRenderable a{ nullptr, wood, 1.0f };
		MeshRenderable b{ nullptr, wood, 2.0f };
		batcher.Build({ &a, &b });
	}

	SECTION("a mirrored transform culls the other face")
	{
		MeshRenderable a{ &s_fence, wood, 1.0f };
		MeshRenderable b{ &s_fence, wood, 2.0f, Vector3(-1.0f, 1.0f, 1.0f) };
		batcher.Build({ &a, &b });
	}

	SECTION("shadow casting is tagged per draw in the stencil buffer")
	{
		MeshRenderable a{ &s_fence, wood, 1.0f };
		MeshRenderable b{ &s_fence, wood, 2.0f, Vector3::UnitScale, false };
		batcher.Build({ &a, &b });
	}

	SECTION("a material without instanced shader")
	{
		const MaterialPtr old = MakeBatchMaterial("Old", false);
		MeshRenderable a{ &s_fence, old, 1.0f };
		MeshRenderable b{ &s_fence, old, 2.0f };
		batcher.Build({ &a, &b });
	}

	REQUIRE(batcher.GetRuns().size() == 2);
	CHECK_FALSE(batcher.GetRuns()[0].IsInstanced());
	CHECK_FALSE(batcher.GetRuns()[1].IsInstanced());
	CHECK(batcher.GetInstances().empty());
}

TEST_CASE("Mirrored renderables merge with each other", "[instance_batcher]")
{
	const MaterialPtr wood = MakeBatchMaterial("Wood");
	MeshRenderable a{ &s_fence, wood, 1.0f, Vector3(-1.0f, 1.0f, 1.0f) };
	MeshRenderable b{ &s_fence, wood, 2.0f, Vector3(1.0f, 1.0f, -1.0f) };

	InstanceBatcher batcher;
	batcher.Build({ &a, &b });

	REQUIRE(batcher.GetRuns().size() == 1);
	CHECK(batcher.GetRuns()[0].instanceCount == 2);
	CHECK(batcher.GetRuns()[0].mirrored);
}

TEST_CASE("The render queue sorts equal material and geometry next to each other", "[instance_batcher][render_queue]")
{
	const MaterialPtr wood = MakeBatchMaterial("Wood");
	const MaterialPtr stone = MakeBatchMaterial("Stone");
	const int geometry[2] = {};

	std::vector<std::unique_ptr<MeshRenderable>> renderables;
	QueuedRenderableCollection collection{ RenderQueueGroupId::Main };
	for (int i = 0; i < 16; ++i)
	{
		renderables.push_back(std::make_unique<MeshRenderable>(&geometry[i % 2], (i / 2) % 2 == 0 ? wood : stone, static_cast<float>(i)));
		collection.AddRenderable(*renderables.back());
	}

	collection.SortByMaterial();

	InstanceBatcher batcher;
	batcher.Build(collection.GetRenderables());
	CHECK(batcher.GetRuns().size() == 4);
	CHECK(batcher.GetInstances().size() == 16);

	SECTION("a renderable added after sorting is sorted in again")
	{
		MeshRenderable late{ &geometry[0], wood, 99.0f };
		collection.AddRenderable(late);
		collection.SortByMaterial();
		batcher.Build(collection.GetRenderables());
		CHECK(batcher.GetRuns().size() == 4);
		CHECK(batcher.GetInstances().size() == 17);
	}
}
