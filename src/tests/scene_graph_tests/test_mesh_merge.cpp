// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "null_device.h"
#include "graphics/graphics_device.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "math/degree.h"
#include "math/quaternion.h"
#include "math/radian.h"
#include "scene_graph/entity.h"
#include "scene_graph/instance_batcher.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/mesh_merge.h"
#include "scene_graph/mesh_serializer.h"
#include "scene_graph/octree_scene.h"
#include "scene_graph/render_operation.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/sub_mesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace mmo;
using mmo::test::EnsureNullDevice;

namespace
{
	const String QuadMaterial = "test/mesh_merge/Quad.hmat";
	const String OverrideMaterial = "test/mesh_merge/Override.hmat";

	/// The unit quad in the XZ plane, facing +Y, as two triangles.
	std::vector<WorldModelMergeVertex> QuadVertices()
	{
		std::vector<WorldModelMergeVertex> v(4);
		v[0].pos = Vector3(0.0f, 0.0f, 0.0f);
		v[1].pos = Vector3(1.0f, 0.0f, 0.0f);
		v[2].pos = Vector3(1.0f, 0.0f, 1.0f);
		v[3].pos = Vector3(0.0f, 0.0f, 1.0f);
		for (auto& vertex : v)
		{
			vertex.normal = Vector3::UnitY;
			vertex.tangent = Vector3::UnitX;
			vertex.binormal = Vector3::UnitZ;
			vertex.color = 0xFFFFFFFF;
		}
		return v;
	}

	const std::vector<uint16> QuadIndices{ 0, 2, 1, 0, 3, 2 };

	/// Adds one submesh holding the quad, in the static mesh layout, to a mesh.
	void AddQuadSubMesh(Mesh& mesh, const String& material)
	{
		GraphicsDevice& device = EnsureNullDevice();

		SubMesh& subMesh = mesh.CreateSubMesh();
		subMesh.useSharedVertices = false;
		subMesh.SetMaterial(MaterialManager::Get().CreateManual(material));

		const std::vector<WorldModelMergeVertex> vertices = QuadVertices();
		subMesh.vertexData = std::make_unique<VertexData>(&device);
		subMesh.vertexData->vertexCount = static_cast<uint32>(vertices.size());
		subMesh.vertexData->vertexStart = 0;

		uint32 offset = 0;
		auto* decl = subMesh.vertexData->vertexDeclaration;
		offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Position).GetSize();
		offset += decl->AddElement(0, offset, VertexElementType::ColorArgb, VertexElementSemantic::Diffuse).GetSize();
		offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Normal).GetSize();
		offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Binormal).GetSize();
		offset += decl->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Tangent).GetSize();
		decl->AddElement(0, offset, VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);
		subMesh.vertexData->vertexBufferBinding->SetBinding(0, device.CreateVertexBuffer(
			static_cast<uint32>(vertices.size()), sizeof(WorldModelMergeVertex), BufferUsage::StaticWriteOnly, vertices.data()));

		subMesh.indexData = std::make_unique<IndexData>();
		subMesh.indexData->indexStart = 0;
		subMesh.indexData->indexCount = static_cast<uint32>(QuadIndices.size());
		subMesh.indexData->indexBuffer = device.CreateIndexBuffer(
			static_cast<uint32>(QuadIndices.size()), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, QuadIndices.data());
	}

	/// A quad mesh with one submesh (or two, both the quad, with different materials).
	MeshPtr QuadMesh(const String& name, const bool twoSubMeshes = false)
	{
		const MeshPtr mesh = MeshManager::Get().CreateManual(name);
		if (mesh->GetSubMeshCount() == 0)
		{
			AddQuadSubMesh(*mesh, QuadMaterial);
			if (twoSubMeshes)
			{
				AddQuadSubMesh(*mesh, OverrideMaterial);
			}
			mesh->SetBounds(AABB(Vector3(0.0f, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 1.0f)));
		}
		return mesh;
	}

	void CheckVector(const Vector3& actual, const Vector3& expected)
	{
		CHECK(actual.x == Approx(expected.x).margin(1e-5f));
		CHECK(actual.y == Approx(expected.y).margin(1e-5f));
		CHECK(actual.z == Approx(expected.z).margin(1e-5f));
	}

	/// Face normal of a triangle from its winding (counter-clockwise front faces).
	Vector3 FaceNormal(const std::vector<WorldModelMergeVertex>& vertices, const std::vector<uint32>& indices, const size_t triangle)
	{
		const Vector3& a = vertices[indices[triangle * 3 + 0]].pos;
		const Vector3& b = vertices[indices[triangle * 3 + 1]].pos;
		const Vector3& c = vertices[indices[triangle * 3 + 2]].pos;
		return (b - a).Cross(c - a).NormalizedCopy();
	}
}

TEST_CASE("Sub mesh geometry is read back from its buffers", "[mesh_merge]")
{
	const MeshPtr mesh = QuadMesh("test/mesh_merge/ReadBack.hmsh");
	REQUIRE(CanMergeMesh(*mesh));

	MeshMergeGeometry geometry;
	REQUIRE(ReadSubMeshGeometry(mesh->GetSubMesh(uint16{0}), geometry));

	REQUIRE(geometry.vertices.size() == 4);
	CheckVector(geometry.vertices[2].pos, Vector3(1.0f, 0.0f, 1.0f));
	CHECK(geometry.indices == std::vector<uint32>{ 0, 2, 1, 0, 3, 2 });
}

TEST_CASE("A mesh with a skeleton or without submeshes cannot be merged", "[mesh_merge]")
{
	const MeshPtr empty = MeshManager::Get().CreateManual("test/mesh_merge/Empty.hmsh");
	CHECK_FALSE(CanMergeMesh(*empty));

	const MeshPtr skinned = QuadMesh("test/mesh_merge/Skinned.hmsh");
	skinned->SetSkeletonName("test/mesh_merge/Skinned.skel");
	CHECK_FALSE(CanMergeMesh(*skinned));
}

TEST_CASE("Two quads with the same material merge into one submesh", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/Quad.hmsh");

	Matrix4 first;
	first.MakeTransform(Vector3(10.0f, 2.0f, -3.0f), Vector3(2.0f, 2.0f, 2.0f), Quaternion::Identity);
	Matrix4 second;
	second.MakeTransform(Vector3(-5.0f, 0.0f, 7.0f), Vector3(1.0f, 1.0f, 1.0f), Quaternion(Radian(Degree(90.0f)), Vector3::UnitY));

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache);
	CHECK(accumulator.Add(*quad, first));
	CHECK(accumulator.Add(*quad, second));

	REQUIRE(accumulator.GetParts().size() == 1);
	const MeshMergeBuckets& buckets = accumulator.GetParts()[0];
	REQUIRE(buckets.size() == 1);
	const MeshMergeBucket& bucket = buckets.begin()->second;
	CHECK(buckets.begin()->first == QuadMaterial);
	REQUIRE(bucket.vertices.size() == 8);
	REQUIRE(bucket.indices.size() == 12);

	const std::vector<WorldModelMergeVertex> source = QuadVertices();
	for (size_t i = 0; i < 4; ++i)
	{
		CheckVector(bucket.vertices[i].pos, first * source[i].pos);
		CheckVector(bucket.vertices[4 + i].pos, second * source[i].pos);
	}
	CHECK(bucket.indices[6] == 4);

	// The merged mesh holds them as one submesh, named so its name is never empty
	MeshMergeBuckets copy = buckets;
	const MeshPtr merged = CreateMergedMesh("test/mesh_merge/Merged", copy);
	REQUIRE(merged);
	REQUIRE(merged->GetSubMeshCount() == 1);
	String name;
	CHECK(merged->GetSubMeshName(0, name));
	CHECK(name == "m0");
	REQUIRE(merged->GetSubMesh(uint16{0}).GetMaterial());
	CHECK(merged->GetSubMesh(uint16{0}).GetMaterial()->GetName() == QuadMaterial);

	MeshMergeGeometry readBack;
	REQUIRE(ReadSubMeshGeometry(merged->GetSubMesh(uint16{0}), readBack));
	REQUIRE(readBack.vertices.size() == 8);
	CheckVector(readBack.vertices[5].pos, second * source[1].pos);
	CHECK(readBack.indices == bucket.indices);
}

TEST_CASE("Merged mesh bounds cover the geometry only, not the origin", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/FarQuad.hmsh");

	// Far from the origin, like a town's outer wall group far from the town's centre
	Matrix4 far;
	far.MakeTransform(Vector3(300.0f, 5.0f, 200.0f), Vector3(1.0f, 1.0f, 1.0f), Quaternion::Identity);

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache);
	REQUIRE(accumulator.Add(*quad, far));

	const MeshPtr merged = CreateMergedMesh("test/mesh_merge/FarMerged", accumulator.GetParts()[0]);
	REQUIRE(merged);

	AABB expected;
	bool first = true;
	for (const WorldModelMergeVertex& vertex : QuadVertices())
	{
		const Vector3 position = far * vertex.pos;
		if (first)
		{
			expected = AABB(position, position);
			first = false;
		}
		else
		{
			expected.Combine(position);
		}
	}

	CheckVector(merged->GetBounds().min, expected.min);
	CheckVector(merged->GetBounds().max, expected.max);
	CHECK(merged->GetBounds().min.x > 250.0f);
}

TEST_CASE("A mirrored placement flips the triangle winding", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/Quad.hmsh");

	Matrix4 mirror;
	mirror.MakeTransform(Vector3::Zero, Vector3(-1.0f, 1.0f, 1.0f), Quaternion::Identity);

	MeshReadBackCache cache;
	MeshMergeAccumulator plain(cache);
	MeshMergeAccumulator mirrored(cache);
	REQUIRE(plain.Add(*quad, Matrix4::Identity));
	REQUIRE(mirrored.Add(*quad, mirror));

	const MeshMergeBucket& a = plain.GetParts()[0].begin()->second;
	const MeshMergeBucket& b = mirrored.GetParts()[0].begin()->second;

	// The source winding faces +Y; mirroring X alone would turn it to -Y, the re-wind keeps it +Y
	CheckVector(FaceNormal(a.vertices, a.indices, 0), Vector3::UnitY);
	CheckVector(FaceNormal(b.vertices, b.indices, 0), Vector3::UnitY);
	CheckVector(FaceNormal(b.vertices, b.indices, 1), Vector3::UnitY);

	CHECK(a.indices == std::vector<uint32>{ 0, 2, 1, 0, 3, 2 });
	CHECK(b.indices == std::vector<uint32>{ 0, 1, 2, 0, 2, 3 });
	CheckVector(b.vertices[1].pos, Vector3(-1.0f, 0.0f, 0.0f));
}

TEST_CASE("Material overrides split submeshes into their own buckets", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/TwoSubMeshes.hmsh", true);
	MaterialManager::Get().CreateManual("test/mesh_merge/Replacement.hmat");

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache);
	REQUIRE(accumulator.Add(*quad, Matrix4::Identity, { "test/mesh_merge/Replacement.hmat", "" }));

	REQUIRE(accumulator.GetParts().size() == 1);
	const MeshMergeBuckets& buckets = accumulator.GetParts()[0];
	REQUIRE(buckets.size() == 2);
	CHECK(buckets.count("test/mesh_merge/Replacement.hmat") == 1);
	CHECK(buckets.count(OverrideMaterial) == 1);
	CHECK(buckets.count(QuadMaterial) == 0);
	REQUIRE(buckets.at("test/mesh_merge/Replacement.hmat").material);
	CHECK(buckets.at("test/mesh_merge/Replacement.hmat").material->GetName() == "test/mesh_merge/Replacement.hmat");
}

TEST_CASE("A bucket above the vertex budget continues in the next part", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/Quad.hmsh");

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache, 6);
	REQUIRE(accumulator.Add(*quad, Matrix4::Identity));
	REQUIRE(accumulator.Add(*quad, Matrix4::GetTrans(Vector3(2.0f, 0.0f, 0.0f))));
	REQUIRE(accumulator.Add(*quad, Matrix4::GetTrans(Vector3(4.0f, 0.0f, 0.0f))));

	const auto& parts = accumulator.GetParts();
	REQUIRE(parts.size() == 3);
	for (const auto& part : parts)
	{
		REQUIRE(part.size() == 1);
		CHECK(part.begin()->second.vertices.size() == 4);
		CHECK(part.begin()->second.indices == std::vector<uint32>{ 0, 2, 1, 0, 3, 2 });
	}
	CheckVector(parts[2].begin()->second.vertices[0].pos, Vector3(4.0f, 0.0f, 0.0f));
}

TEST_CASE("Merged geometry never holds non-finite values", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/Quad.hmsh");

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache);

	// A non-finite placement is refused outright
	Matrix4 broken = Matrix4::Identity;
	broken[0][3] = std::nanf("");
	CHECK_FALSE(accumulator.Add(*quad, broken));
	CHECK(accumulator.GetParts().empty());

	// A flattening (singular) scale has no inverse transpose; the normals stay unit length and finite
	Matrix4 flat;
	flat.MakeTransform(Vector3::Zero, Vector3(1.0f, 0.0f, 1.0f), Quaternion::Identity);
	REQUIRE(accumulator.Add(*quad, flat));
	REQUIRE(accumulator.GetParts().size() == 1);
	for (const auto& v : accumulator.GetParts()[0].begin()->second.vertices)
	{
		CHECK(std::isfinite(v.pos.x));
		CHECK(std::isfinite(v.pos.y));
		CHECK(std::isfinite(v.pos.z));
		CHECK(v.normal.GetLength() == Approx(1.0f));
		CHECK(v.tangent.GetLength() == Approx(1.0f));
		CHECK(v.binormal.GetLength() == Approx(1.0f));
	}
}

TEST_CASE("A merged mesh survives a save and load", "[mesh_merge]")
{
	const MeshPtr quad = QuadMesh("test/mesh_merge/Quad.hmsh");

	Matrix4 placed;
	placed.MakeTransform(Vector3(3.0f, 1.0f, -2.0f), Vector3(-2.0f, 1.0f, 1.0f), Quaternion::Identity);

	MeshReadBackCache cache;
	MeshMergeAccumulator accumulator(cache);
	REQUIRE(accumulator.Add(*quad, placed));
	const std::vector<uint32> expectedIndices = accumulator.GetParts()[0].begin()->second.indices;
	const MeshPtr merged = CreateMergedMesh("test/mesh_merge/Saved", accumulator.GetParts()[0]);
	REQUIRE(merged);

	std::vector<char> buffer;
	{
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		MeshSerializer serializer;
		serializer.Serialize(merged, writer, mesh_version::Latest);
	}

	auto loaded = std::make_shared<Mesh>("test/mesh_merge/Loaded");
	{
		io::MemorySource source{ buffer };
		io::Reader reader{ source };
		MeshDeserializer deserializer{ *loaded };
		REQUIRE(deserializer.Read(reader));
	}

	REQUIRE(loaded->GetSubMeshCount() == 1);
	String name;
	CHECK(loaded->GetSubMeshName(0, name));
	CHECK(name == "m0");
	REQUIRE(loaded->GetSubMesh(uint16{0}).GetMaterial());
	CHECK(loaded->GetSubMesh(uint16{0}).GetMaterial()->GetName() == QuadMaterial);
	REQUIRE(CanMergeMesh(*loaded));

	MeshMergeGeometry geometry;
	REQUIRE(ReadSubMeshGeometry(loaded->GetSubMesh(uint16{0}), geometry));
	REQUIRE(geometry.vertices.size() == 4);
	const std::vector<WorldModelMergeVertex> source = QuadVertices();
	for (size_t i = 0; i < 4; ++i)
	{
		CheckVector(geometry.vertices[i].pos, placed * source[i].pos);
		CheckVector(geometry.vertices[i].normal, Vector3::UnitY);
	}
	CHECK(geometry.indices == expectedIndices);
}

TEST_CASE("The geometry in a mesh file is the one in the buffers of the loaded mesh", "[mesh_merge]")
{
	const MeshPtr quads = QuadMesh("test/mesh_merge/TwoQuads.hmsh", true);
	for (const MeshVersion version : { mesh_version::Version_0_3, mesh_version::Latest })
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		MeshSerializer serializer;
		serializer.Serialize(quads, writer, version);

		std::vector<MeshMergeGeometry> fromFile;
		io::MemorySource source{ buffer };
		io::Reader reader{ source };
		REQUIRE(ReadMeshGeometry(reader, fromFile));
		REQUIRE(fromFile.size() == 2);

		for (uint16 i = 0; i < 2; ++i)
		{
			MeshMergeGeometry fromBuffers;
			REQUIRE(ReadSubMeshGeometry(quads->GetSubMesh(i), fromBuffers));
			CHECK(fromFile[i].indices == fromBuffers.indices);
			REQUIRE(fromFile[i].vertices.size() == fromBuffers.vertices.size());
			CHECK(std::memcmp(fromFile[i].vertices.data(), fromBuffers.vertices.data(), fromBuffers.vertices.size() * sizeof(WorldModelMergeVertex)) == 0);
		}

		// A file cut off is refused instead of giving half a mesh
		std::vector<char> damaged(buffer.begin(), buffer.end() - buffer.size() / 3);
		io::MemorySource damagedSource{ damaged };
		io::Reader damagedReader{ damagedSource };
		CHECK_FALSE(ReadMeshGeometry(damagedReader, fromFile));
	}
}

TEST_CASE("Meshes placed at least three times are instanced, rarer ones merged", "[mesh_merge]")
{
	CHECK(MinInstancedPlacements == 3);

	// Three placements of the lamp are instanced (references); two of the wall are merged. The same
	// mesh with another material override is a different key.
	const std::vector<String> keys{ "Lamp.hmsh", "Wall.hmsh", "Lamp.hmsh", "Wall.hmsh", "Lamp.hmsh", "Lamp.hmsh\nRed.hmat" };
	const std::vector<bool> repeated = FindRepeatedPlacements(keys);
	CHECK(repeated == std::vector<bool>{ true, false, true, false, true, false });

	CHECK(FindRepeatedPlacements(keys, 2) == std::vector<bool>{ true, true, true, true, true, false });
	CHECK(FindRepeatedPlacements({}).empty());
}

namespace
{
	/// A bucket with the quad, moved along X.
	MeshMergeBucket MakeQuadBucket(const String& materialName, const MaterialType type, const bool twoSided, const float x)
	{
		const MaterialPtr material = std::make_shared<Material>(materialName);
		material->SetType(type);
		material->SetTwoSided(twoSided);

		MeshMergeBucket bucket;
		bucket.material = material;
		bucket.vertices = QuadVertices();
		for (WorldModelMergeVertex& vertex : bucket.vertices)
		{
			vertex.pos.x += x;
		}
		bucket.indices.assign(QuadIndices.begin(), QuadIndices.end());
		return bucket;
	}

	/// The number of triangles of every draw an entity queues.
	std::vector<size_t> GetDraws(Entity& entity, const bool shadowMap)
	{
		std::vector<size_t> draws;
		RenderQueue queue;
		queue.SetQueueingShadowCasters(shadowMap);
		queue.SetJoiningModelShadows(shadowMap);
		const scoped_connection connection{ queue.renderableQueued.connect(
			[&draws](Renderable& renderable, uint8, uint16, RenderQueue&)
			{
				RenderOperation operation(0);
				renderable.PrepareRenderOperation(operation);
				draws.push_back(operation.indexData->indexCount / 3);
				return true;
			}) };
		entity.PopulateRenderQueue(queue);
		std::sort(draws.begin(), draws.end());
		return draws;
	}
}

TEST_CASE("The solid parts of a merged model are one draw in a shadow map", "[mesh_merge]")
{
	EnsureNullDevice();

	MeshMergeBuckets buckets;
	buckets["a_empty"];
	buckets["b_stone"] = MakeQuadBucket("b_stone", MaterialType::Opaque, false, 0.0f);
	buckets["c_leaves"] = MakeQuadBucket("c_leaves", MaterialType::Masked, false, 10.0f);
	buckets["d_wood"] = MakeQuadBucket("d_wood", MaterialType::Opaque, false, 20.0f);
	buckets["e_cloth"] = MakeQuadBucket("e_cloth", MaterialType::Opaque, true, 30.0f);
	buckets["f_sail"] = MakeQuadBucket("f_sail", MaterialType::Opaque, true, 40.0f);
	buckets["g_roof"] = MakeQuadBucket("g_roof", MaterialType::Opaque, false, 50.0f);

	const MeshPtr merged = CreateMergedMesh("test/mesh_merge/Shadow", buckets);
	REQUIRE(merged);
	AddShadowSubMeshes(*merged, buckets);

	// The triangles keep their place: wood starts behind the four vertices of stone
	REQUIRE(merged->GetShadowSubMeshes().size() == 2);
	const SubMesh& solid = *merged->GetShadowSubMeshes()[0];
	REQUIRE(solid.vertexData->vertexCount == 12);
	const VertexBufferPtr& buffer = solid.vertexData->vertexBufferBinding->GetBuffer(0);
	REQUIRE(buffer->GetVertexSize() == sizeof(Vector3));
	const auto* positions = static_cast<const Vector3*>(buffer->Map(LockOptions::ReadOnly));
	CheckVector(positions[5], Vector3(21.0f, 0.0f, 0.0f));
	buffer->Unmap();
	const auto* indices = static_cast<const uint32*>(solid.indexData->indexBuffer->Map(LockOptions::ReadOnly));
	CHECK(indices[6] == 4);
	CHECK(indices[7] == 6);
	solid.indexData->indexBuffer->Unmap();

	// An input layout that lacks an element of the material's shader cannot be created
	for (const VertexElement& element : merged->GetSubMesh(uint16{ 0 }).vertexData->vertexDeclaration->GetElements())
	{
		const VertexElement* own = solid.vertexData->vertexDeclaration->FindElementBySemantic(element.GetSemantic());
		REQUIRE(own);
		CHECK(own->GetOffset() + own->GetSize() <= sizeof(Vector3));
	}

	Entity entity("Building", merged);
	CHECK(GetDraws(entity, false) == std::vector<size_t>{ 2, 2, 2, 2, 2, 2 });
	// Leaves, both two-sided parts, the three solid ones
	CHECK(GetDraws(entity, true) == std::vector<size_t>{ 2, 4, 6 });

	// The joined parts go by the materials of the mesh
	entity.SetMaterial(MakeQuadBucket("other", MaterialType::Masked, false, 0.0f).material);
	CHECK(GetDraws(entity, true) == std::vector<size_t>{ 2, 2, 2, 2, 2, 2 });
}

TEST_CASE("Cells of a town next to each other are one draw per material", "[mesh_merge]")
{
	EnsureNullDevice();

	// Two cells with stone and wood. The packer gets them by material
	const MeshMergeBucket stone = MakeQuadBucket("stone", MaterialType::Opaque, false, 0.0f);
	const MeshMergeBucket wood = MakeQuadBucket("wood", MaterialType::Opaque, false, 10.0f);
	std::vector<MeshMergeBuckets> cells(3);
	for (MeshMergeBuckets& cell : cells)
	{
		cell["stone"] = stone;
		cell["wood"] = wood;
	}

	MergedGeometryPacker packer;
	for (const char* material : { "stone", "wood" })
	{
		for (const MeshMergeBuckets& cell : cells)
		{
			packer.Add(cell.at(material));
		}
	}
	CHECK(packer.Find(cells[0].at("stone")) == nullptr);
	CHECK(packer.CreateNextBuffers());
	CHECK(packer.IsDone());
	CHECK_FALSE(packer.CreateNextBuffers());

	OctreeScene scene;
	std::vector<Entity*> entities;
	for (size_t i = 0; i < cells.size(); ++i)
	{
		const String name = "test/mesh_merge/Cell" + std::to_string(i);
		const MeshPtr mesh = CreateMergedMesh(name, cells[i], {}, &packer);
		REQUIRE(mesh);

		// The indices count from the start of the shared vertices
		const SubMesh& part = mesh->GetSubMesh(1);
		REQUIRE(part.indexData->indexBuffer->GetIndexSize() == IndexBufferSize::Index_32);
		const auto* indices = static_cast<const uint32*>(part.indexData->indexBuffer->Map(LockOptions::ReadOnly)) + part.indexData->indexStart;
		for (size_t index = 0; index < QuadIndices.size(); ++index)
		{
			CHECK(indices[index] == part.vertexData->vertexStart + QuadIndices[index]);
		}
		part.indexData->indexBuffer->Unmap();

		entities.push_back(scene.CreateEntity(name, mesh));
		scene.GetRootSceneNode().CreateChildSceneNode(name)->AttachObject(*entities.back());
	}

	const auto getDraws = [](const std::vector<Entity*>& visible)
	{
		std::vector<Renderable*> renderables;
		RenderQueue queue;
		const scoped_connection connection{ queue.renderableQueued.connect(
			[&renderables](Renderable& renderable, uint8, uint16, RenderQueue&)
			{
				renderables.push_back(&renderable);
				return true;
			}) };
		for (Entity* entity : visible)
		{
			entity->PopulateRenderQueue(queue);
		}

		QueuedRenderableCollection collection(0);
		for (Renderable* renderable : renderables)
		{
			collection.AddRenderable(*renderable);
		}
		collection.SortByMaterial(0);

		InstanceBatcher batcher;
		batcher.Build(collection.GetRenderables());
		std::vector<size_t> draws;
		for (const InstancedDrawRun& run : batcher.GetRuns())
		{
			draws.push_back(run.joinedIndexCount);
		}
		std::sort(draws.begin(), draws.end());
		return draws;
	};

	// In whatever order they are queued
	CHECK(getDraws({ entities[2], entities[0], entities[1] }) == std::vector<size_t>{ 18, 18 });

	// A gap splits the range
	CHECK(getDraws({ entities[0], entities[2] }) == std::vector<size_t>{ 0, 0, 0, 0 });

	// So does a cell somewhere else
	entities[2]->GetParentSceneNode()->SetPosition(Vector3(5.0f, 0.0f, 0.0f));
	CHECK(getDraws({ entities[0], entities[1], entities[2] }) == std::vector<size_t>{ 0, 0, 12, 12 });
}

TEST_CASE("Shared buffers stay within their budget", "[mesh_merge]")
{
	EnsureNullDevice();

	// Four vertices each
	std::vector<MeshMergeBucket> buckets(3, MakeQuadBucket("stone", MaterialType::Opaque, false, 0.0f));
	buckets.emplace_back();

	MergedGeometryPacker packer(8);
	for (const MeshMergeBucket& bucket : buckets)
	{
		packer.Add(bucket);
	}

	CHECK(packer.CreateNextBuffers());
	CHECK_FALSE(packer.IsDone());
	CHECK(packer.CreateNextBuffers());
	CHECK(packer.IsDone());

	REQUIRE(packer.Find(buckets[2]) != nullptr);
	CHECK(packer.Find(buckets[0])->vertexBuffer == packer.Find(buckets[1])->vertexBuffer);
	CHECK(packer.Find(buckets[1])->indexStart == 6);
	CHECK(packer.Find(buckets[2])->vertexBuffer != packer.Find(buckets[0])->vertexBuffer);
	CHECK(packer.Find(buckets[2])->vertexStart == 0);
	CHECK(packer.Find(buckets[3]) == nullptr);

	// One that is larger than the budget still gets its place
	MergedGeometryPacker tiny(2);
	tiny.Add(buckets[0]);
	CHECK(tiny.CreateNextBuffers());
	CHECK(tiny.Find(buckets[0]) != nullptr);
}
