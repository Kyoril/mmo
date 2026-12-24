// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "graphics/graphics_device.h"
#include "graphics/material.h"
#include "null_device.h"
#include "scene_graph/entity.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_serializer.h"
#include "scene_graph/render_operation.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/skinned_shadow_geometry.h"
#include "scene_graph/sub_entity.h"
#include "scene_graph/sub_mesh.h"

#include <cstring>
#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	/// A material a skinned part can be drawn with.
	MaterialPtr MakeFigureMaterial(const std::string_view name, const MaterialType type = MaterialType::Opaque)
	{
		const uint8 code[4] = {};
		auto material = std::make_shared<Material>(name);
		material->SetType(type);
		material->GetVertexShader(VertexShaderType::SkinnedHigh) = test::EnsureNullDevice().CreateShader(ShaderType::VertexShader, code, sizeof(code));
		return material;
	}

	/// A skinned mesh of triangle strips in a row: part n has n + 1 triangles and hangs on bone n.
	MeshPtr MakeFigureMesh(const String& name, const uint16 partCount, const MaterialPtr& material, const bool withShadowGeometry = true)
	{
		test::EnsureNullDevice();

		auto skeleton = std::make_shared<Skeleton>(name + ".skel");
		skeleton->CreateBone("root");
		skeleton->SetBindingPose();

		const auto mesh = std::make_shared<Mesh>(name);
		std::vector<SkinnedPartSource> sources;
		for (uint16 part = 0; part < partCount; ++part)
		{
			SkinnedPartSource& source = sources.emplace_back();
			source.part = part;
			for (uint32 v = 0; v < part + 3u; ++v)
			{
				source.positions.emplace_back(static_cast<float>(part), static_cast<float>(v), 0.0f);
			}
			for (uint32 t = 0; t <= part; ++t)
			{
				source.indices.insert(source.indices.end(), { t, t + 1, t + 2 });
			}

			const auto vertexCount = static_cast<uint32>(source.positions.size());
			SubMesh& subMesh = mesh->CreateSubMesh();
			subMesh.useSharedVertices = false;
			subMesh.SetMaterial(material);
			subMesh.vertexData = std::make_unique<VertexData>();
			subMesh.vertexData->vertexCount = vertexCount;
			uint32 offset = 0;
			for (const auto& [type, semantic] : { std::pair{ VertexElementType::Float3, VertexElementSemantic::Position },
				std::pair{ VertexElementType::ColorArgb, VertexElementSemantic::Diffuse }, std::pair{ VertexElementType::Float3, VertexElementSemantic::Normal },
				std::pair{ VertexElementType::Float3, VertexElementSemantic::Binormal }, std::pair{ VertexElementType::Float3, VertexElementSemantic::Tangent },
				std::pair{ VertexElementType::Float2, VertexElementSemantic::TextureCoordinate } })
			{
				offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, type, semantic).GetSize();
			}

			std::vector<uint8> vertices(static_cast<size_t>(vertexCount) * offset, 0);
			for (uint32 v = 0; v < vertexCount; ++v)
			{
				std::memcpy(&vertices[static_cast<size_t>(v) * offset], &source.positions[v], sizeof(Vector3));
				subMesh.AddBoneAssignment(VertexBoneAssignment{ v, part, 1.0f });
			}
			subMesh.vertexData->vertexBufferBinding->SetBinding(0, GraphicsDevice::Get().CreateVertexBuffer(vertexCount, offset, BufferUsage::StaticWriteOnly, vertices.data()));

			subMesh.indexData = std::make_unique<IndexData>();
			subMesh.indexData->indexCount = source.indices.size();
			subMesh.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(source.indices.size(), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, source.indices.data());
		}
		mesh->SetSkeleton(skeleton);
		mesh->UpdateCompiledBoneAssignments();

		if (withShadowGeometry)
		{
			mesh->SetSkinnedShadowGeometry(std::make_unique<SkinnedShadowGeometry>(*mesh, sources));
		}
		return mesh;
	}

	std::vector<uint32> ReadIndices(const IndexData& data)
	{
		const auto* first = static_cast<const uint32*>(data.indexBuffer->Map(LockOptions::ReadOnly));
		std::vector<uint32> indices(first + data.indexStart, first + data.indexStart + data.indexCount);
		data.indexBuffer->Unmap();
		return indices;
	}

	/// What an entity draws into a shadow map: the number of triangles of every draw.
	std::vector<size_t> GetShadowDraws(Entity& entity, const bool merging = true)
	{
		std::vector<Renderable*> renderables;
		RenderQueue queue;
		queue.SetMergingFigureParts(merging);
		const scoped_connection connection{ queue.renderableQueued.connect(
			[&renderables](Renderable& renderable, uint8, uint16, RenderQueue&)
			{
				renderables.push_back(&renderable);
				return true;
			}) };
		entity.PopulateRenderQueue(queue);

		std::vector<size_t> draws;
		for (Renderable* renderable : renderables)
		{
			RenderOperation operation(0);
			renderable->PrepareRenderOperation(operation);
			REQUIRE(operation.indexData);
			CHECK(operation.vertexConstantBuffers.size() == 1);
			CHECK(operation.material == renderable->GetMaterial());
			draws.push_back(operation.indexData->indexCount / 3);
		}
		return draws;
	}
}

TEST_CASE("The parts of a figure are joined into one triangle list", "[skinned_shadow]")
{
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Joined.hmsh", 3, MakeFigureMaterial("Skin"));
	SkinnedShadowGeometry* geometry = mesh->GetSkinnedShadowGeometry();
	REQUIRE(geometry);

	// Part 0 has 3 vertices, part 1 has 4: the triangles of part 2 start behind them
	const std::shared_ptr<IndexData> indices = geometry->GetIndices({ 0, 2 });
	REQUIRE(indices);
	CHECK(ReadIndices(*indices) == std::vector<uint32>{ 0, 1, 2, 7, 8, 9, 8, 9, 10, 9, 10, 11 });

	const VertexData& vertexData = geometry->GetVertexData();
	REQUIRE(vertexData.vertexCount == 3 + 4 + 5);
	const VertexBufferPtr& buffer = vertexData.vertexBufferBinding->GetBuffer(0);
	REQUIRE(buffer->GetVertexSize() == sizeof(SkinnedShadowGeometry::Vertex));
	const auto* vertices = static_cast<const SkinnedShadowGeometry::Vertex*>(buffer->Map(LockOptions::ReadOnly));
	CHECK(vertices[8].position == Vector3(2.0f, 1.0f, 0.0f));

	// The shader counts bones from one
	CHECK(vertices[8].boneIndices[0] == 3);
	CHECK(vertices[8].boneIndices[1] == 0);
	CHECK(vertices[8].boneWeights[0] == 1.0f);
	buffer->Unmap();
}

TEST_CASE("The joined vertices declare all a skinned vertex shader asks for", "[skinned_shadow]")
{
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Declaration.hmsh", 2, MakeFigureMaterial("Skin"));
	REQUIRE(mesh->GetSkinnedShadowGeometry());

	// An input layout that lacks an element of the shader cannot be created. The part's own one is known to work.
	const VertexDeclaration& joined = *mesh->GetSkinnedShadowGeometry()->GetVertexData().vertexDeclaration;
	for (const VertexElement& element : mesh->GetSubMesh(uint16{ 0 }).vertexData->vertexDeclaration->GetElements())
	{
		CAPTURE(static_cast<int>(element.GetSemantic()));
		const VertexElement* own = joined.FindElementBySemantic(element.GetSemantic());
		REQUIRE(own);
		CHECK(own->GetOffset() + own->GetSize() <= sizeof(SkinnedShadowGeometry::Vertex));
	}
}

TEST_CASE("Figures dressed alike share their triangle list", "[skinned_shadow]")
{
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Shared.hmsh", 3, MakeFigureMaterial("Skin"));
	SkinnedShadowGeometry* geometry = mesh->GetSkinnedShadowGeometry();
	REQUIRE(geometry);

	std::shared_ptr<IndexData> guard = geometry->GetIndices({ 0, 1 });
	REQUIRE(guard);
	CHECK(geometry->GetIndices({ 0, 1 }) == guard);
	CHECK(geometry->GetIndices({ 0, 2 }) != guard);

	// Nothing is kept for a look nobody wears any more
	const std::weak_ptr<IndexData> forgotten = guard;
	guard.reset();
	CHECK(forgotten.expired());
	CHECK(geometry->GetIndices({ 0, 1 }));
}

TEST_CASE("A part without bone weights is not joined", "[skinned_shadow]")
{
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Rigid.hmsh", 2, MakeFigureMaterial("Skin"), false);
	mesh->GetSubMesh(uint16{ 1 }).ClearBoneAssignments();

	SkinnedPartSource skinned{ 0, std::vector<Vector3>(3), { 0, 1, 2 } };
	SkinnedPartSource rigid{ 1, std::vector<Vector3>(4), { 0, 1, 2 } };
	const SkinnedShadowGeometry geometry(*mesh, { skinned, rigid });
	CHECK(geometry.HasPart(0));
	CHECK_FALSE(geometry.HasPart(1));
	CHECK_FALSE(geometry.HasPart(2));
}

TEST_CASE("A figure is drawn into a shadow map in one call", "[skinned_shadow]")
{
	const MaterialPtr skin = MakeFigureMaterial("Skin");
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Figure.hmsh", 4, skin);
	Entity entity("Figure", mesh);
	REQUIRE(GetShadowDraws(entity) == std::vector<size_t>{ 1 + 2 + 3 + 4 });

	SECTION("different opaque materials make no difference")
	{
		entity.GetSubEntity(2)->SetMaterial(MakeFigureMaterial("Cloth"));
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1 + 2 + 3 + 4 });
	}

	SECTION("a piece of armour taken off is gone from the shadow")
	{
		entity.GetSubEntity(3)->SetVisible(false);
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1 + 2 + 3 });

		entity.GetSubEntity(3)->SetVisible(true);
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1 + 2 + 3 + 4 });
	}

	SECTION("cut-out parts need their texture and stay on their own")
	{
		entity.GetSubEntity(1)->SetMaterial(MakeFigureMaterial("Hair", MaterialType::Masked));
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 2, 1 + 3 + 4 });
	}

	SECTION("a figure that dissolves gives up the merged draw")
	{
		for (uint16 part = 0; part < 4; ++part)
		{
			entity.GetSubEntity(part)->SetMaterial(MakeFigureMaterial("Dissolve", MaterialType::Masked));
		}
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1, 2, 3, 4 });
	}

	SECTION("parts seen from both sides are culled differently and get a draw of their own")
	{
		const MaterialPtr cape = MakeFigureMaterial("Cape");
		cape->SetTwoSided(true);
		entity.GetSubEntity(0)->SetMaterial(cape);
		entity.GetSubEntity(2)->SetMaterial(cape);
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 2 + 4, 1 + 3 });
	}

	SECTION("a material that cannot be skinned stays on its own")
	{
		entity.GetSubEntity(1)->SetMaterial(std::make_shared<Material>("Old"));
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 2, 1 + 3 + 4 });
	}

	SECTION("a figure that fades keeps its parts, which go into another group")
	{
		entity.SetOpacity(0.7f);
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1, 2, 3, 4 });
	}

	SECTION("a changed mesh takes its own triangles")
	{
		entity.SetMesh(MakeFigureMesh("test/skinned_shadow/Other.hmsh", 2, skin));
		CHECK(GetShadowDraws(entity) == std::vector<size_t>{ 1 + 2 });
	}

	SECTION("every other pass draws the parts, for their materials")
	{
		CHECK(GetShadowDraws(entity, false) == std::vector<size_t>{ 1, 2, 3, 4 });
	}
}

TEST_CASE("A mesh loaded from a file can draw its figures in one call", "[skinned_shadow][mesh_serializer]")
{
	MaterialManager::Get().CreateManual("Skin");
	MaterialManager::Get().CreateManual("Fur");
	const MeshPtr mesh = MakeFigureMesh("test/skinned_shadow/Saved.hmsh", 3, MakeFigureMaterial("Skin"), false);
	const auto load = [](const MeshPtr& source)
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		MeshSerializer().Serialize(source, writer, mesh_version::Latest);

		auto loaded = std::make_shared<Mesh>("test/skinned_shadow/Loaded.hmsh");
		io::MemorySource memory{ buffer };
		io::Reader reader{ memory };
		MeshDeserializer deserializer{ *loaded };
		REQUIRE(deserializer.Read(reader));
		return loaded;
	};

	const MeshPtr loaded = load(mesh);
	REQUIRE(loaded->GetSkinnedShadowGeometry());
	const std::shared_ptr<IndexData> indices = loaded->GetSkinnedShadowGeometry()->GetIndices({ 1, 2 });
	REQUIRE(indices);
	CHECK(ReadIndices(*indices) == std::vector<uint32>{ 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 9, 10, 11 });

	SECTION("until its parts change, as in the editor")
	{
		loaded->DestroySubMesh(uint16{ 0 });
		CHECK(loaded->GetSkinnedShadowGeometry() == nullptr);
	}

	SECTION("a mesh of one part has nothing to join")
	{
		CHECK(load(MakeFigureMesh("test/skinned_shadow/Wolf.hmsh", 1, MakeFigureMaterial("Fur"), false))->GetSkinnedShadowGeometry() == nullptr);
	}
}
