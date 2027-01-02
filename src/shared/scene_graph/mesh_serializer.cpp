// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "mesh_serializer.h"

#include <cmath>
#include <cstring>
#include <ranges>

#include "material_manager.h"
#include "mesh.h"
#include "mesh_merge.h"

#include "binary_io/memory_source.h"
#include "binary_io/writer.h"

#include "base/chunk_writer.h"
#include "base/vector.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"

namespace mmo
{
	static const ChunkMagic MeshChunkMagic = { {'M', 'E', 'S', 'H'} };
	static const ChunkMagic MeshVertexChunk= { {'V', 'E', 'R', 'T'} };
	static const ChunkMagic MeshIndexChunk= { {'I', 'N', 'D', 'X'} };
	static const ChunkMagic MeshSubMeshChunk = { {'S', 'U', 'B', 'M'} };
	static const ChunkMagic TagsChunk = { {'T', 'A', 'G', 'S'} };
	static const ChunkMagic MeshSkeletonChunk = MakeChunkMagic('SKEL');
	static const ChunkMagic MeshBoneChunk = MakeChunkMagic('BONE');
	static const ChunkMagic MeshCollisionChunk = MakeChunkMagic('COLL');
	static const ChunkMagic MeshCollisionRecipeChunk = MakeChunkMagic('CSRC');
	static const ChunkMagic MeshSoundEmittersChunk = MakeChunkMagic('SNDS');
	static const ChunkMagic MeshParticlesChunk = MakeChunkMagic('PART');

	/// Layout version of the SNDS chunk payload, written as its first byte.
	static constexpr uint8 SoundEmittersChunkVersion = 1;

	namespace
	{
		/// Reads size bytes in one source call. Element-wise reads cost one istream call each,
		/// which made a character mesh load take tens of milliseconds.
		bool ReadBlock(io::Reader& reader, void* dest, const size_t size)
		{
			if (!reader)
			{
				return false;
			}

			if (size > 0 && reader.getSource()->read(static_cast<char*>(dest), size) != size)
			{
				reader.setFailure();
				return false;
			}

			return true;
		}

		/// Whether the source still holds size bytes. Checked before sizing a buffer from a count
		/// in the file, so a corrupt count fails the read instead of allocating gigabytes.
		bool HasBytes(const io::Reader& reader, const size_t size)
		{
			const io::ISource* source = reader.getSource();
			return reader && source->position() <= source->size() && size <= source->size() - source->position();
		}

		bool AllFinite(const float* values, const size_t count)
		{
			for (size_t i = 0; i < count; ++i)
			{
				if (!std::isfinite(values[i]))
				{
					return false;
				}
			}

			return true;
		}

		/// File layout per vertex of a sub mesh: position, color, uvw, normal, binormal, tangent.
		struct FileVertex
		{
			float position[3];
			uint32 color;
			float uvw[3];
			float normal[3];
			float binormal[3];
			float tangent[3];
		};
		static_assert(sizeof(FileVertex) == 64);

		/// Reads the vertices of a sub mesh. Like the float reads this replaces, it rejects NaN and infinity (the
		/// unused w is skipped unchecked).
		bool ReadSubMeshVertices(io::Reader& reader, const uint32 vertexCount, std::vector<WorldModelMergeVertex>& vertices)
		{
			if (!HasBytes(reader, static_cast<size_t>(vertexCount) * sizeof(FileVertex)))
			{
				return false;
			}

			std::vector<FileVertex> fileVertices(vertexCount);
			if (!ReadBlock(reader, fileVertices.data(), fileVertices.size() * sizeof(FileVertex)))
			{
				return false;
			}

			vertices.resize(vertexCount);
			for (uint32 i = 0; i < vertexCount; ++i)
			{
				const FileVertex& in = fileVertices[i];
				if (!AllFinite(in.position, 3) || !AllFinite(in.uvw, 2) || !AllFinite(in.normal, 3) || !AllFinite(in.binormal, 3) || !AllFinite(in.tangent, 3))
				{
					reader.setFailure();
					return false;
				}

				WorldModelMergeVertex& out = vertices[i];
				out.pos = Vector3(in.position[0], in.position[1], in.position[2]);
				out.color = in.color;
				out.normal = Vector3(in.normal[0], in.normal[1], in.normal[2]);
				out.binormal = Vector3(in.binormal[0], in.binormal[1], in.binormal[2]);
				out.tangent = Vector3(in.tangent[0], in.tangent[1], in.tangent[2]);
				out.uv[0] = in.uvw[0];
				out.uv[1] = in.uvw[1];
			}

			return true;
		}
	}

	void WriteVertexData(const VertexData& vertexData, io::Writer& writer)
	{
		writer << io::write<uint32>(vertexData.vertexCount);

		// Get shared vertex data
		const auto buffer = vertexData.vertexBufferBinding->GetBuffer(0);

		auto bufferData = static_cast<uint8*>(buffer->Map(LockOptions::ReadOnly));
		ASSERT(bufferData);

		for (size_t i = 0; i < vertexData.vertexCount; ++i)
		{
			const VertexElement* posElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Position);
			float* position = nullptr;
			posElement->BaseVertexPointerToElement(bufferData, &position);
			writer
				<< io::write<float>(*position++)
				<< io::write<float>(*position++)
				<< io::write<float>(*position++);

			const VertexElement* colElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Diffuse);
			uint32* color = nullptr;
			colElement->BaseVertexPointerToElement(bufferData, &color);
			writer
				<< io::write<uint32>(*color++);

			const VertexElement* texElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::TextureCoordinate);
			float* tex = nullptr;
			texElement->BaseVertexPointerToElement(bufferData, &tex);
			writer
				<< io::write<float>(*tex++)
				<< io::write<float>(*tex++)
				<< io::write<float>(0.0f);

			const VertexElement* normalElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Normal);
			float* normal = nullptr;
			normalElement->BaseVertexPointerToElement(bufferData, &normal);
			writer
				<< io::write<float>(*normal++)
				<< io::write<float>(*normal++)
				<< io::write<float>(*normal++);

			const VertexElement* binormalElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Binormal);
			float* binormal = nullptr;
			binormalElement->BaseVertexPointerToElement(bufferData, &binormal);
			writer
				<< io::write<float>(*binormal++)
				<< io::write<float>(*binormal++)
				<< io::write<float>(*binormal++);

			const VertexElement* tangentElement = vertexData.vertexDeclaration->FindElementBySemantic(VertexElementSemantic::Tangent);
			float* tangent = nullptr;
			tangentElement->BaseVertexPointerToElement(bufferData, &tangent);
			writer
				<< io::write<float>(*tangent++)
				<< io::write<float>(*tangent++)
				<< io::write<float>(*tangent++);

			bufferData += vertexData.vertexDeclaration->GetVertexSize(0);
		}

		buffer->Unmap();
	}

	void WriteIndexData(const IndexData& indexData, io::Writer& writer)
	{
		writer
			<< io::write<uint32>(indexData.indexCount)
			<< io::write<uint8>(indexData.indexBuffer->GetIndexSize());

		if (indexData.indexBuffer->GetIndexSize() == IndexBufferSize::Index_16)
		{
			const uint16* indices = reinterpret_cast<uint16*>(indexData.indexBuffer->Map(LockOptions::ReadOnly));
			ASSERT(indices);

			for (size_t i = 0; i < indexData.indexCount; ++i)
			{
				writer << io::write<uint16>(*indices++);
			}
		}
		else
		{
			const uint32* indices = reinterpret_cast<uint32*>(indexData.indexBuffer->Map(LockOptions::ReadOnly));
			ASSERT(indices);

			for (size_t i = 0; i < indexData.indexCount; ++i)
			{
				writer << io::write<uint32>(*indices++);
			}
		}

		indexData.indexBuffer->Unmap();
	}

	void MeshSerializer::Serialize(const MeshPtr& mesh, io::Writer& writer, MeshVersion version, const CollisionRecipe* recipe)
	{
		if (version == mesh_version::Latest)
		{
			version = mesh_version::Version_0_3_2;
		}

		// Write the vertex chunk data
		ChunkWriter meshChunk{ MeshChunkMagic, writer };
		{
			writer << io::write<uint32>(version);
		}
		meshChunk.Finish();

		if (mesh->sharedVertexData)
		{
			// Write the vertex chunk data
			ChunkWriter vertexChunkWriter{ MeshVertexChunk, writer };
			{
				WriteVertexData(*mesh->sharedVertexData, writer);
			}
			vertexChunkWriter.Finish();
		}

		if (mesh->HasSkeleton())
		{
			ChunkWriter skeletonChunkWriter{ MeshSkeletonChunk, writer };
			{
				writer
					<< io::write_dynamic_range<uint16>(mesh->GetSkeletonName());
			}
			skeletonChunkWriter.Finish();
		}

		// Collision tree available?
		if (!mesh->GetCollisionTree().IsEmpty())
		{
			ChunkWriter collisionChunk{ MeshCollisionChunk, writer };
			writer << mesh->GetCollisionTree();
			collisionChunk.Finish();
		}

		// Editor-only collision recipe; runtime readers skip it.
		if (recipe && version >= mesh_version::Version_0_3_2)
		{
			ChunkWriter recipeChunk{ MeshCollisionRecipeChunk, writer };
			writer << *recipe;
			recipeChunk.Finish();
		}

		if (!mesh->GetParticleAttachments().empty() && version >= mesh_version::Version_0_3_2)
		{
			ChunkWriter particles{ MeshParticlesChunk, writer };
			writer << io::write<uint8>(1) << io::write<uint16>(mesh->GetParticleAttachments().size());
			for (const auto& attachment : mesh->GetParticleAttachments())
			{
				writer << io::write_dynamic_range<uint16>(attachment.bone)
					<< io::write_dynamic_range<uint16>(attachment.particleSystem)
					<< io::write<float>(attachment.offset.x)
					<< io::write<float>(attachment.offset.y)
					<< io::write<float>(attachment.offset.z);
			}
			particles.Finish();
		}

		// Looping positional sounds. Readers from 0x0302 on skip chunks they do not know, so older
		// clients and the servers load these meshes unchanged.
		if (!mesh->GetSoundEmitters().empty() && version >= mesh_version::Version_0_3_2)
		{
			ChunkWriter soundChunk{ MeshSoundEmittersChunk, writer };
			writer
				<< io::write<uint8>(SoundEmittersChunkVersion)
				<< io::write<uint16>(mesh->GetSoundEmitters().size());
			for (const MeshSoundEmitter& emitter : mesh->GetSoundEmitters())
			{
				writer
					<< io::write<uint32>(emitter.soundEntryId)
					<< io::write<float>(emitter.offset.x)
					<< io::write<float>(emitter.offset.y)
					<< io::write<float>(emitter.offset.z)
					<< io::write<float>(emitter.volume)
					<< io::write<float>(emitter.maxDistance);
			}
			soundChunk.Finish();
		}

		// Write submesh chunks
		bool hasTags = false;
		uint16 submeshIndex = 0;
		for (const auto& submesh : mesh->GetSubMeshes())
		{
			hasTags = hasTags || submesh->HasTags();

			ChunkWriter submeshChunkWriter{ MeshSubMeshChunk, writer };
			{
				// Try to get name of the submesh
				String name;
				mesh->GetSubMeshName(submeshIndex++, name);

				// Write material name
				writer << io::write_dynamic_range<uint8>(name);
				writer << io::write_dynamic_range<uint16>(submesh->GetMaterial() ? submesh->GetMaterial()->GetName() : "Models/Default.hmat");

				// Write vertex data
				writer << io::write<uint8>(submesh->useSharedVertices);

				if (version >= mesh_version::Version_0_3_1)
				{
					writer << io::write<uint8>(submesh->IsVisibleByDefault());
				}
				
				if (!submesh->useSharedVertices)
				{
					WriteVertexData(*submesh->vertexData, writer);
				}

				// Write index data
				writer << io::write<uint8>(submesh->indexData != nullptr);
				if (submesh->indexData)
				{
					WriteIndexData(*submesh->indexData, writer);
				}

				// Write vertex bone assignments
				const uint32 vertexBoneAssignmentCount = submesh->GetBoneAssignments().size();
				writer << io::write<uint32>(vertexBoneAssignmentCount);

				for (const auto& [vertexIndex, boneIndex, weight] : submesh->GetBoneAssignments() | std::views::values)
				{
					writer
						<< io::write<uint32>(vertexIndex)
						<< io::write<uint16>(boneIndex)
						<< io::write<float>(weight);
				}
			}
			submeshChunkWriter.Finish();
		}

		// For each sub mesh, now write the tags
		if (hasTags)
		{
			ChunkWriter tagsChunk{ TagsChunk, writer };
			{
				const size_t entityCountPos = writer.Sink().Position();

				uint16 entityCount = 0;
				writer << io::write<uint16>(entityCount);
				
				for (uint16 i = 0; i < mesh->GetSubMeshCount(); ++i)
				{
					const auto& submesh = mesh->GetSubMesh(i);
					if (submesh.HasTags())
					{
						entityCount++;

						writer << io::write<uint16>(i);
						writer << io::write<uint8>(submesh.TagCount());

						for (uint8 tagIndex = 0; tagIndex < submesh.TagCount(); ++tagIndex)
						{
							writer << io::write_dynamic_range<uint8>(submesh.GetTag(tagIndex));
						}
					}
				}

				// Overwrite real entity count
				writer.Sink().Overwrite(entityCountPos, reinterpret_cast<const char*>(&entityCount), sizeof(entityCount));
			}
			tagsChunk.Finish();
		}
	}

	MeshDeserializer::MeshDeserializer(Mesh& mesh)
		: m_mesh(mesh)
	{
		m_entry = MeshEntry{};

		AddChunkHandler(*MeshChunkMagic, true, *this, &MeshDeserializer::ReadMeshChunk);
	}

	bool MeshDeserializer::ReadMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		uint32 version;
		reader >> io::read<uint32>(version);

		m_version = static_cast<MeshVersion>(version);
		if (version < mesh_version::Version_0_3)
		{
			WLOG("Mesh '" << m_mesh.GetName() << "' is using an old file format, please consider upgrading it!");
		}

		if (reader)
		{
			if (version >= mesh_version::Version_0_1)
			{
				AddChunkHandler(*MeshVertexChunk, false, *this, &MeshDeserializer::ReadVertexChunk);
				AddChunkHandler(*MeshIndexChunk, false, *this, &MeshDeserializer::ReadIndexChunk);
				AddChunkHandler(*MeshSubMeshChunk, false, *this, &MeshDeserializer::ReadSubMeshChunk);
				AddChunkHandler(*MeshSkeletonChunk, false, *this, &MeshDeserializer::ReadSkeletonChunk);
				AddChunkHandler(*MeshBoneChunk, false, *this, &MeshDeserializer::ReadBoneChunk);

				if (version >= mesh_version::Version_0_2)
				{
					AddChunkHandler(*MeshVertexChunk, false, *this, &MeshDeserializer::ReadVertexV2Chunk);

					if (version >= mesh_version::Version_0_3)
					{
						AddChunkHandler(*MeshSubMeshChunk, false, *this, &MeshDeserializer::ReadSubMeshChunkV3);
						AddChunkHandler(*MeshCollisionChunk, false, *this, &MeshDeserializer::ReadCollisionChunk);
						AddChunkHandler(*TagsChunk, false, *this, &MeshDeserializer::ReadTagsChunk);

						// Chunk no longer supported in V03 because there is no longer global index data
						RemoveChunkHandler(*MeshIndexChunk);

						if (version >= mesh_version::Version_0_3_2)
						{
							// The collision recipe is editor-only data; the editor reads it with
							// ReadMeshCollisionRecipe. From this version on, chunks a reader does not
							// know are skipped instead of failing the load.
							AddChunkHandler(*MeshCollisionRecipeChunk, false, [](io::Reader& chunkReader, uint32, const uint32 chunkSize)
							{
								chunkReader >> io::skip(chunkSize);
								return static_cast<bool>(chunkReader);
							});
							AddChunkHandler(*MeshSoundEmittersChunk, false, *this, &MeshDeserializer::ReadSoundEmittersChunk);
							AddChunkHandler(*MeshParticlesChunk, false, *this, &MeshDeserializer::ReadParticleAttachmentsChunk);
							SetIgnoreUnhandledChunks(true);
						}
					}
				}
			}
			else
			{
				ELOG("Unknown mesh version!");
				return false;
			}
		}

		return reader;
	}

	bool MeshDeserializer::ReadVertexChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		uint32 vertexCount;
		reader >> io::read<uint32>(vertexCount);
		
		m_entry.vertices.clear();
		m_entry.vertices.reserve(vertexCount);
				
		AABB boundingBox;

		auto min = Vector3(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
		auto max = Vector3(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());

		// Iterate through vertices
		for (size_t i = 0; i < vertexCount; ++i)
		{
			Vertex v{};
			reader
				>> io::read<float>(v.position[0])
				>> io::read<float>(v.position[1])
				>> io::read<float>(v.position[2]);

			min = TakeMinimum(v.position, min);
			max = TakeMaximum(v.position, max);

			// Color
			reader
				>> io::read<uint32>(v.color);

			// Uvw
			reader
				>> io::read<float>(v.texCoord[0])
				>> io::read<float>(v.texCoord[1])
				>> io::skip<float>();

			// Normal
			reader
				>> io::read<float>(v.normal[0])
				>> io::read<float>(v.normal[1])
				>> io::read<float>(v.normal[2]);
						
			m_entry.vertices.emplace_back(std::move(v));
		}

		const AABB box { min, max };
		boundingBox.Combine(box);

		m_mesh.SetBounds(boundingBox);
		
		return reader;
	}

	bool MeshDeserializer::ReadVertexV2Chunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		uint32 vertexCount;
		reader >> io::read<uint32>(vertexCount);
		
		m_entry.vertices.clear();
		m_entry.vertices.reserve(vertexCount);
		
		AABB boundingBox;

		auto min = Vector3(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
		auto max = Vector3(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());
		
		float tmp = 0.0f;

		// Iterate through vertices
		for (size_t i = 0; i < vertexCount; ++i)
		{
			Vertex v {};
			reader
				>> io::read<float>(v.position[0])
				>> io::read<float>(v.position[1])
				>> io::read<float>(v.position[2]);

			min = TakeMinimum(v.position, min);
			max = TakeMaximum(v.position, max);

			// Color
			reader
				>> io::read<uint32>(v.color);

			// Uvw
			reader
				>> io::read<float>(v.texCoord[0])
				>> io::read<float>(v.texCoord[1])
				>> io::read<float>(tmp);

			// Normal
			reader
				>> io::read<float>(v.normal[0])
				>> io::read<float>(v.normal[1])
				>> io::read<float>(v.normal[2]);
			
			// Binormal
			reader
				>> io::read<float>(v.binormal[0])
				>> io::read<float>(v.binormal[1])
				>> io::read<float>(v.binormal[2]);
			
			// Tangent
			reader
				>> io::read<float>(v.tangent[0])
				>> io::read<float>(v.tangent[1])
				>> io::read<float>(v.tangent[2]);
			
			m_entry.vertices.emplace_back(std::move(v));
		}
		
		const AABB box { min, max };
		boundingBox.Combine(box);

		m_mesh.SetBounds(boundingBox);
		
		return reader;
	}

	bool MeshDeserializer::ReadIndexChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		uint32 indexCount = 0;
		bool use16BitIndices = false;
		if (!(reader
			>> io::read<uint32>(indexCount)
			>> io::read<uint8>(use16BitIndices)))
		{
			return false;
		}

		m_entry.indices.clear();
		m_entry.indices.reserve(indexCount);

		if (use16BitIndices)
		{
			std::vector<uint16> indices;
			indices.resize(indexCount);

			for (uint16& index : indices)
			{
				reader >> io::read<uint16>(index);
				m_entry.indices.emplace_back(index);
				m_entry.maxIndex = std::max<uint32>(m_entry.maxIndex, index);
			}
		}
		else
		{
			std::vector<uint32> indices;
			indices.resize(indexCount);

			for (uint32& index : indices)
			{
				reader >> io::read<uint32>(index);
				m_entry.indices.emplace_back(index);
				m_entry.maxIndex = std::max(m_entry.maxIndex, index);
			}
		}
		
		return reader;
	}

	bool MeshDeserializer::ReadSubMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		String materialName;
		reader >> io::read_container<uint16>(materialName);

		uint32 indexStart = 0, indexEnd = 0;
		reader >> io::read<uint32>(indexStart) >> io::read<uint32>(indexEnd);

		auto& subMesh = m_mesh.CreateSubMesh();

		MaterialPtr material = MaterialManager::Get().Load(materialName);
		if (!material)
		{
			material = MaterialManager::Get().Load("Models/Default.hmat");
		}
		subMesh.SetMaterial(material);
		subMesh.useSharedVertices = true;
		subMesh.indexData = std::make_unique<IndexData>();
		subMesh.indexData->indexStart = indexStart;
		subMesh.indexData->indexCount = indexEnd - indexStart;
		subMesh.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(m_entry.indices.size(), IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, m_entry.indices.data());
		// TODO: IndexBuffer?

		SubMeshEntry entry{};
		entry.material = materialName;
		entry.indexOffset = indexStart;
		entry.triangleCount = (indexEnd - indexStart) / 3;
        m_entry.subMeshes.push_back(entry);
		
		return reader;
	}

	bool MeshDeserializer::ReadSubMeshChunkV3(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		AABB bounds = m_mesh.GetBounds();

		String name;
		if (!(reader >> io::read_container<uint8>(name)))
		{
			ELOG("Failed to read submesh name");
			return false;
		}

		String materialName;
		reader >> io::read_container<uint16>(materialName);

		MaterialPtr material = MaterialManager::Get().Load(materialName);
		if (!material)
		{
			material = MaterialManager::Get().Load("Models/Default.hmat");
			ASSERT(material);
		}

		// Create the sub mesh
		auto& subMesh = m_mesh.CreateSubMesh();
		if (!name.empty())
		{
			m_mesh.NameSubMesh(m_mesh.GetSubMeshCount() - 1, name);
		}

		subMesh.SetMaterial(material);

		bool useSharedVertices = false;
		if (!(reader >> io::read<uint8>(useSharedVertices)))
		{
			ELOG("Failed to read submesh useSharedVertices");
			return false;
		}

		subMesh.useSharedVertices = useSharedVertices;

		if (m_version >= mesh_version::Version_0_3_1)
		{
			bool visibleByDefault = true;
			if (!(reader >> io::read<uint8>(visibleByDefault)))
			{
				ELOG("Failed to read submesh visibleByDefault");
				return false;
			}

			subMesh.SetVisibleByDefault(visibleByDefault);
		}

		SkinnedPartSource source;
		source.part = static_cast<uint16>(m_mesh.GetSubMeshCount() - 1);

		std::vector<WorldModelMergeVertex> vertices;
		if (!useSharedVertices)
		{
			// Read vertex data
			subMesh.vertexData = std::make_unique<VertexData>();

			uint32 vertexCount = 0;
			if (!(reader >> io::read<uint32>(vertexCount)))
			{
				ELOG("Failed to read submesh vertexCount");
				return false;
			}

			subMesh.vertexData->vertexCount = vertexCount;
			subMesh.vertexData->vertexStart = 0;

			// Setup vertex buffer binding
			uint32 offset = 0;
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Position).GetSize();
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::ColorArgb, VertexElementSemantic::Diffuse).GetSize();
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Normal).GetSize();
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Binormal).GetSize();
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::Float3, VertexElementSemantic::Tangent).GetSize();
			offset += subMesh.vertexData->vertexDeclaration->AddElement(0, offset, VertexElementType::Float2, VertexElementSemantic::TextureCoordinate).GetSize();

			ASSERT(offset == sizeof(WorldModelMergeVertex));
			if (!ReadSubMeshVertices(reader, vertexCount, vertices))
			{
				ELOG("Failed to read submesh vertex data");
				return false;
			}

			for (const WorldModelMergeVertex& vertex : vertices)
			{
				bounds.Combine(vertex.pos);
			}

			VertexBufferPtr bufferPtr = GraphicsDevice::Get().CreateVertexBuffer(vertexCount, subMesh.vertexData->vertexDeclaration->GetVertexSize(0), BufferUsage::StaticWriteOnly, vertices.data());
			subMesh.vertexData->vertexBufferBinding->SetBinding(0, bufferPtr);
		}

		// Read index data
		bool hasIndexData = false;
		if (!(reader >> io::read<uint8>(hasIndexData)))
		{
			ELOG("Failed to read submesh hasIndexData");
			return false;
		}

		if (hasIndexData)
		{
			subMesh.indexData = std::make_unique<IndexData>();

			uint32 indexCount = 0;
			IndexBufferSize indexSize;
			if (!(reader >> io::read<uint32>(indexCount) >> io::read<uint8>(indexSize)))
			{
				ELOG("Failed to read submesh indexCount or indexSize");
				return false;
			}

			subMesh.indexData->indexCount = indexCount;
			subMesh.indexData->indexStart = 0;

			if (indexSize == IndexBufferSize::Index_16)
			{
				std::vector<uint16> indices(indexCount, 0);
				if (!ReadBlock(reader, indices.data(), indices.size() * sizeof(uint16)))
				{
					ELOG("Failed to read submesh indices");
					return false;
				}

				subMesh.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(indexCount, IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, indices.data());
				source.indices.assign(indices.begin(), indices.end());
			}
			else
			{
				std::vector<uint32> indices(indexCount, 0);
				if (!ReadBlock(reader, indices.data(), indices.size() * sizeof(uint32)))
				{
					ELOG("Failed to read submesh indices");
					return false;
				}

				subMesh.indexData->indexBuffer = GraphicsDevice::Get().CreateIndexBuffer(indexCount, IndexBufferSize::Index_32, BufferUsage::StaticWriteOnly, indices.data());
				source.indices = std::move(indices);
			}
		}

		// Read bone assignments
		uint32 vertexBoneAssignmentCount = 0;
		if (!(reader >> io::read<uint32>(vertexBoneAssignmentCount)))
		{
			ELOG("Failed to read submesh vertexBoneAssignmentCount");
			return false;
		}

		// Packed in the file: uint32 vertex index, uint16 bone index, float weight.
		constexpr size_t assignmentSize = sizeof(uint32) + sizeof(uint16) + sizeof(float);
		if (!HasBytes(reader, static_cast<size_t>(vertexBoneAssignmentCount) * assignmentSize))
		{
			ELOG("Failed to read submesh vertexBoneAssignment");
			return false;
		}

		std::vector<char> assignmentData(static_cast<size_t>(vertexBoneAssignmentCount) * assignmentSize);
		if (!ReadBlock(reader, assignmentData.data(), assignmentData.size()))
		{
			ELOG("Failed to read submesh vertexBoneAssignment");
			return false;
		}

		for (uint32 i = 0; i < vertexBoneAssignmentCount; ++i)
		{
			const char* data = &assignmentData[static_cast<size_t>(i) * assignmentSize];
			VertexBoneAssignment assign;
			std::memcpy(&assign.vertexIndex, data, sizeof(uint32));
			std::memcpy(&assign.boneIndex, data + sizeof(uint32), sizeof(uint16));
			std::memcpy(&assign.weight, data + sizeof(uint32) + sizeof(uint16), sizeof(float));
			if (!std::isfinite(assign.weight))
			{
				reader.setFailure();
				ELOG("Failed to read submesh vertexBoneAssignment");
				return false;
			}

			subMesh.AddBoneAssignment(assign);
		}

		if (vertexBoneAssignmentCount > 0 && !vertices.empty() && !source.indices.empty())
		{
			source.positions.reserve(vertices.size());
			for (const WorldModelMergeVertex& vertex : vertices)
			{
				source.positions.push_back(vertex.pos);
			}
			m_skinnedParts.push_back(std::move(source));
		}

		// Update bounding box
		m_mesh.SetBounds(bounds);

		return true;
	}

	bool MeshDeserializer::ReadSkeletonChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		String skeletonName;
		reader >> io::read_container<uint16>(skeletonName);
		if (reader)
		{
			m_entry.skeletonName = skeletonName;
			m_mesh.SetSkeletonName(skeletonName);
		}

		return reader;
	}

	bool MeshDeserializer::ReadBoneChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		VertexBoneAssignment assign;
		if (reader
			>> io::read<uint32>(assign.vertexIndex)
			>> io::read<uint16>(assign.boneIndex)
			>> io::read<float>(assign.weight))
		{
			m_mesh.AddBoneAssignment(assign);

			m_entry.boneAssignments.emplace_back(assign);
		}

		return reader;
	}

	bool MeshDeserializer::ReadCollisionChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		reader >> m_mesh.m_collisionTree;
		return reader;
	}

	bool MeshDeserializer::ReadParticleAttachmentsChunk(io::Reader& reader, uint32, const uint32 chunkSize)
	{
		if (chunkSize < 1 || !HasBytes(reader, chunkSize))
		{
			return false;
		}
		const size_t end = reader.getSource()->position() + chunkSize;
		uint8 layout = 0;
		reader >> io::read<uint8>(layout);
		if (layout != 1)
		{
			reader >> io::skip(chunkSize - 1);
			return static_cast<bool>(reader);
		}

		uint16 count = 0;
		if (chunkSize < 3 || !(reader >> io::read<uint16>(count)) || count > (chunkSize - 3) / 18)
		{
			return false;
		}
		std::vector<MeshParticleAttachment> attachments(count);
		for (auto& attachment : attachments)
		{
			if (!(reader >> io::read_container<uint16>(attachment.bone)
				>> io::read_container<uint16>(attachment.particleSystem)
				>> io::read<float>(attachment.offset.x)
				>> io::read<float>(attachment.offset.y)
				>> io::read<float>(attachment.offset.z)) || reader.getSource()->position() > end
				|| attachment.bone.empty() || attachment.particleSystem.empty()
				|| !std::isfinite(attachment.offset.x) || !std::isfinite(attachment.offset.y) || !std::isfinite(attachment.offset.z))
			{
				return false;
			}
		}
		if (reader.getSource()->position() != end)
		{
			return false;
		}
		m_mesh.SetParticleAttachments(std::move(attachments));
		return true;
	}

	bool MeshDeserializer::ReadSoundEmittersChunk(io::Reader& reader, uint32 chunkHeader, const uint32 chunkSize)
	{
		const size_t chunkStart = reader.getSource()->position();

		uint8 layoutVersion = 0;
		uint16 count = 0;
		if (!(reader >> io::read<uint8>(layoutVersion) >> io::read<uint16>(count)))
		{
			ELOG("Mesh '" << m_mesh.GetName() << "': truncated sound emitter chunk");
			return false;
		}

		// A newer layout is not an error: the mesh just plays no sounds in this build.
		if (layoutVersion != SoundEmittersChunkVersion)
		{
			WLOG("Mesh '" << m_mesh.GetName() << "': unsupported sound emitter layout " << static_cast<uint32>(layoutVersion) << ", skipping");
			reader >> io::skip(chunkSize - (reader.getSource()->position() - chunkStart));
			return static_cast<bool>(reader);
		}

		std::vector<MeshSoundEmitter> emitters(count);
		for (MeshSoundEmitter& emitter : emitters)
		{
			if (!(reader
				>> io::read<uint32>(emitter.soundEntryId)
				>> io::read<float>(emitter.offset.x)
				>> io::read<float>(emitter.offset.y)
				>> io::read<float>(emitter.offset.z)
				>> io::read<float>(emitter.volume)
				>> io::read<float>(emitter.maxDistance)))
			{
				ELOG("Mesh '" << m_mesh.GetName() << "': truncated sound emitter chunk");
				return false;
			}
		}

		m_mesh.SetSoundEmitters(std::move(emitters));
		return true;
	}

	bool MeshDeserializer::ReadTagsChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		uint16 entityCount;
		if ((reader >> io::read<uint16>(entityCount)) && entityCount > 0)
		{
			for (uint16 i = 0; i < entityCount; ++i)
			{
				uint16 index;
				if (reader >> io::read<uint16>(index))
				{
					if (index >= m_mesh.GetSubMeshCount())
					{
						ELOG("Invalid submesh index in tags chunk");
						return false;
					}

					uint8 tagCount;
					if ((reader >> io::read<uint8>(tagCount)) && tagCount > 0)
					{
						for (uint8 i = 0; i < tagCount; ++i)
						{
							if (String tag; reader >> io::read_container<uint8>(tag))
							{
								m_mesh.GetSubMesh(index).AddTag(tag);
							}
						}
					}
				}
			}
		}

		return reader;
	}

	void MeshDeserializer::CalculateBinormalsAndTangents()
	{
		// Iterate over each triangle...
		for (int i = 0; i < m_entry.indices.size(); i += 3)
		{
			// Get the vertices for that triangle
			auto& v1 = m_entry.vertices[m_entry.indices[i+0]];
			auto& v2 = m_entry.vertices[m_entry.indices[i+1]];
			auto& v3 = m_entry.vertices[m_entry.indices[i+2]];
			
			// Calculate the two vectors for this face.
			const Vector3 edge1 = v2.position - v1.position;
			const Vector3 edge2 = v3.position - v1.position;
			const Vector3 deltaUV1 = v2.texCoord - v1.texCoord;
			const Vector3 deltaUV2 = v3.texCoord - v1.texCoord;

			// Calculate the denominator of the tangent/binormal equation.
			const float denominator = 1.0f / (deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y);
			
			// Calculate the cross products and multiply by the coefficient to get the tangent and binormal.
			const auto tangent = Vector3(
				(deltaUV2.y * edge1.x - deltaUV1.y * edge2.x) * denominator,
				(deltaUV2.y * edge1.y - deltaUV1.y * edge2.y) * denominator,
				(deltaUV2.y * edge1.z - deltaUV1.y * edge2.z) * denominator
			).NormalizedCopy();

			const auto binormal = Vector3(
				(-deltaUV2.x * edge1.x + deltaUV1.x * edge2.x) * denominator,
				(-deltaUV2.x * edge1.y + deltaUV1.x * edge2.y) * denominator,
				(-deltaUV2.x * edge1.z + deltaUV1.x * edge2.z) * denominator
			).NormalizedCopy();

			v1.binormal = binormal;
			v2.binormal = binormal;
			v3.binormal = binormal;

			v1.tangent = tangent;
			v2.tangent = tangent;
			v3.tangent = tangent;
		}
	}

	void MeshDeserializer::CreateHardwareBuffers()
	{
		if (m_version < mesh_version::Version_0_2 || (!m_entry.vertices.empty() && m_entry.vertices[0].binormal.IsNearlyEqual(Vector3::Zero)))
		{
			CalculateBinormalsAndTangents();
		}

		// Any vertexdata?
		if (!m_entry.vertices.empty())
		{
			std::vector<POS_COL_NORMAL_BINORMAL_TANGENT_TEX_VERTEX> vertices;
			vertices.resize(m_entry.vertices.size());

			for (size_t i = 0; i < vertices.size(); ++i)
			{
				const auto& v = m_entry.vertices[i];
				vertices[i].pos = v.position;
				vertices[i].color = v.color;
				vertices[i].normal = v.normal;
				vertices[i].binormal = v.binormal;
				vertices[i].tangent = v.tangent;
				vertices[i].uv[0] = v.texCoord.x;
				vertices[i].uv[1] = v.texCoord.y;
			}

			m_mesh.sharedVertexData = std::make_unique<VertexData>();
			m_mesh.sharedVertexData->vertexCount = vertices.size();

			VertexDeclaration* decl = m_mesh.sharedVertexData->vertexDeclaration;
			decl->AddElement(0, 0, VertexElementType::Float3, VertexElementSemantic::Position);
			decl->AddElement(0, decl->GetVertexSize(0), VertexElementType::Color, VertexElementSemantic::Diffuse);
			decl->AddElement(0, decl->GetVertexSize(0), VertexElementType::Float3, VertexElementSemantic::Normal);
			decl->AddElement(0, decl->GetVertexSize(0), VertexElementType::Float3, VertexElementSemantic::Binormal);
			decl->AddElement(0, decl->GetVertexSize(0), VertexElementType::Float3, VertexElementSemantic::Tangent);
			decl->AddElement(0, decl->GetVertexSize(0), VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);

			const uint32 vertexSize = decl->GetVertexSize(0);
			const VertexBufferPtr buffer = GraphicsDevice::Get().CreateVertexBuffer(m_mesh.sharedVertexData->vertexCount, vertexSize, BufferUsage::StaticWriteOnly, vertices.data());
			m_mesh.sharedVertexData->vertexBufferBinding->SetBinding(0, buffer);
		}

		if (m_mesh.HasSkeleton())
		{
			m_mesh.UpdateCompiledBoneAssignments();

			if (m_skinnedParts.size() > 1)
			{
				m_mesh.SetSkinnedShadowGeometry(std::make_unique<SkinnedShadowGeometry>(m_mesh, m_skinnedParts));
			}
		}
	}

	bool MeshDeserializer::OnReadFinished()
	{
		CreateHardwareBuffers();
		
		return true;
	}

	collision_recipe_read::Type ReadMeshCollisionRecipe(io::Reader& reader, CollisionRecipe& out_recipe)
	{
		while (reader)
		{
			uint32 chunkId = 0, chunkSize = 0;
			if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)))
			{
				break;
			}

			if (chunkId == *MeshCollisionRecipeChunk)
			{
				// Parse only the chunk's own bytes, so a damaged recipe can neither read into the
				// next chunk nor claim more data than the file holds.
				io::ISource& source = *reader.getSource();
				if (chunkSize > source.size() - source.position())
				{
					return collision_recipe_read::Corrupt;
				}

				std::vector<char> bytes(chunkSize);
				if (chunkSize > 0 && source.read(bytes.data(), chunkSize) != chunkSize)
				{
					return collision_recipe_read::Corrupt;
				}

				io::MemorySource chunkSource{ bytes.data(), bytes.data() + bytes.size() };
				io::Reader chunkReader{ chunkSource };
				CollisionRecipe recipe;
				chunkReader >> recipe;
				if (!chunkReader)
				{
					return collision_recipe_read::Corrupt;
				}

				out_recipe = std::move(recipe);
				return collision_recipe_read::Read;
			}

			reader >> io::skip(chunkSize);
		}

		return collision_recipe_read::Absent;
	}

	bool ReadMeshGeometry(io::Reader& reader, std::vector<MeshMergeGeometry>& out_geometry)
	{
		out_geometry.clear();

		uint32 chunkId = 0, chunkSize = 0, version = 0;
		if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize) >> io::read<uint32>(version))
			|| chunkId != *MeshChunkMagic || chunkSize != sizeof(version) || version < mesh_version::Version_0_3)
		{
			return false;
		}

		io::ISource& source = *reader.getSource();
		while (source.position() < source.size())
		{
			if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)) || !HasBytes(reader, chunkSize))
			{
				return false;
			}

			const size_t chunkEnd = source.position() + chunkSize;
			if (chunkId == *MeshSubMeshChunk)
			{
				String name, materialName;
				bool useSharedVertices = false, visibleByDefault = true, hasIndexData = false;
				reader >> io::read_container<uint8>(name) >> io::read_container<uint16>(materialName) >> io::read<uint8>(useSharedVertices);
				if (version >= mesh_version::Version_0_3_1)
				{
					reader >> io::read<uint8>(visibleByDefault);
				}

				uint32 vertexCount = 0, indexCount = 0;
				IndexBufferSize indexSize = IndexBufferSize::Index_16;
				MeshMergeGeometry& geometry = out_geometry.emplace_back();
				if (!reader || useSharedVertices
					|| !(reader >> io::read<uint32>(vertexCount))
					|| !ReadSubMeshVertices(reader, vertexCount, geometry.vertices)
					|| !(reader >> io::read<uint8>(hasIndexData)) || !hasIndexData
					|| !(reader >> io::read<uint32>(indexCount) >> io::read<uint8>(indexSize)))
				{
					return false;
				}

				if (!HasBytes(reader, static_cast<size_t>(indexCount) * (indexSize == IndexBufferSize::Index_16 ? sizeof(uint16) : sizeof(uint32))))
				{
					return false;
				}

				if (indexSize == IndexBufferSize::Index_16)
				{
					std::vector<uint16> indices(indexCount);
					if (!ReadBlock(reader, indices.data(), indices.size() * sizeof(uint16)))
					{
						return false;
					}
					geometry.indices.assign(indices.begin(), indices.end());
				}
				else
				{
					geometry.indices.resize(indexCount);
					if (!ReadBlock(reader, geometry.indices.data(), geometry.indices.size() * sizeof(uint32)))
					{
						return false;
					}
				}
			}

			if (source.position() > chunkEnd)
			{
				return false;
			}
			reader >> io::skip(chunkEnd - source.position());
		}

		return static_cast<bool>(reader);
	}
}
