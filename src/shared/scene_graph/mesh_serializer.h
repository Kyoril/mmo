// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/chunk_reader.h"
#include "base/typedefs.h"
#include "math/collision_recipe.h"
#include "math/vector3.h"

#include <vector>
#include <span>

#include "mesh.h"
#include "skinned_shadow_geometry.h"

namespace io
{
	class Writer;
}

namespace mmo
{
	class Mesh;
	struct MeshMergeGeometry;

	namespace mesh_version
	{
		enum Type
		{
			Latest = -1,

			Version_0_1 = 0x0100,
			Version_0_2 = 0x0200,
			Version_0_3 = 0x0300,
			Version_0_3_1 = 0x0301,
			/// @brief Adds the optional editor-only collision recipe chunk (CSRC); unknown chunks are ignored from here on.
			Version_0_3_2 = 0x0302
		};	
	}

	typedef mesh_version::Type MeshVersion;
	
	/// Represents a single vertex of a mesh.
	struct Vertex final
	{
		/// Position vector
		Vector3 position{};

		/// Normal vector
		Vector3 normal{};
		
		/// Binormal vector
		Vector3 binormal{};

		/// Tangent vector
		Vector3 tangent{};

		/// Texture coordinates
		Vector3 texCoord{};

		/// Vertex color
		uint32 color { 0xffffffff };

		Vertex() = default;
		~Vertex() = default;

		Vertex(const Vertex& other)
		{
			position = other.position;
			normal = other.normal;
			binormal = other.binormal;
			tangent = other.tangent;
			texCoord = other.texCoord;
			color = other.color;
		}

		Vertex& operator=(const Vertex& other)
		{
			position = other.position;
			normal = other.normal;
			binormal = other.binormal;
			tangent = other.tangent;
			texCoord = other.texCoord;
			color = other.color;
			return *this;
		}
	};
	
	struct SubMeshEntry final
	{
		String material { "Default" };
		uint32 indexOffset { 0 };
		uint32 triangleCount { 0 };

		SubMeshEntry() = default;
		~SubMeshEntry() = default;

		SubMeshEntry(const SubMeshEntry& other)
		{
			material = other.material;
			indexOffset = other.indexOffset;
			triangleCount = other.triangleCount;
		}

		SubMeshEntry& operator=(const SubMeshEntry& other)
		{
			material = other.material;
			indexOffset = other.indexOffset;
			triangleCount = other.triangleCount;
			return *this;
		}
	};

	/// Contains mesh data.
	struct MeshEntry final
	{
		/// Name of the mesh.
		std::string name{};

		std::string skeletonName{};

		/// Vertex data.
		std::vector<Vertex> vertices{};

		/// Index data.
		std::vector<uint32> indices{};

		std::vector<VertexBoneAssignment> boneAssignments{};

		/// Max index to determine whether we can use 16 bit index buffers.
		uint32 maxIndex { 0 };

		std::vector<SubMeshEntry> subMeshes{};

		MeshEntry() = default;
		~MeshEntry() = default;

		MeshEntry(const MeshEntry& other)
		{
			name = other.name;
			maxIndex = other.maxIndex;
			skeletonName = other.skeletonName;

			std::copy(other.vertices.begin(), other.vertices.end(), std::back_inserter(vertices));
			std::copy(other.indices.begin(), other.indices.end(), std::back_inserter(indices));
			std::copy(other.subMeshes.begin(), other.subMeshes.end(), std::back_inserter(subMeshes));
			std::copy(other.boneAssignments.begin(), other.boneAssignments.end(), std::back_inserter(boneAssignments));
		}

		MeshEntry& operator=(const MeshEntry& other)
		{
			vertices.clear();
			indices.clear();
			subMeshes.clear();
			boneAssignments.clear();

			name = other.name;
			maxIndex = other.maxIndex;
			skeletonName = other.skeletonName;

			std::copy(other.vertices.begin(), other.vertices.end(), std::back_inserter(vertices));
			std::copy(other.indices.begin(), other.indices.end(), std::back_inserter(indices));
			std::copy(other.subMeshes.begin(), other.subMeshes.end(), std::back_inserter(subMeshes));
			std::copy(other.boneAssignments.begin(), other.boneAssignments.end(), std::back_inserter(boneAssignments));

			return *this;
		}
	};


	class MeshSerializer
	{
	public:
		/// @brief Writes a mesh file.
		/// @param mesh The mesh to write.
		/// @param writer Destination.
		/// @param version File format version; Latest is the newest.
		/// @param recipe Editor-only collision recipe, written as a CSRC chunk when non-null and version >= 0x0302.
		void Serialize(const MeshPtr& mesh, io::Writer& writer, MeshVersion version = mesh_version::Latest, const CollisionRecipe* recipe = nullptr);
	};
	
	/// @brief Implementation of the ChunkReader to read chunked mesh files.
	class MeshDeserializer : public ChunkReader
	{
	public:
		/// @brief Creates a new instance of the MeshDeserializer class and initializes it.
		/// @param mesh The mesh which will be updated by this reader.
		explicit MeshDeserializer(Mesh& mesh);

	protected:
		bool ReadMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadVertexChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadVertexV2Chunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadIndexChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadSubMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadSubMeshChunkV3(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadSkeletonChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadBoneChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadCollisionChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadTagsChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadSoundEmittersChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);
		bool ReadParticleAttachmentsChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

	protected:
		void CalculateBinormalsAndTangents();
		void CreateHardwareBuffers();

		bool OnReadFinished() override;

	public:
		const MeshEntry& GetMeshEntry() const { return m_entry; }

	private:
		MeshVersion m_version;
		MeshEntry m_entry;
		Mesh& m_mesh;

		/// The skinned parts, kept until their bone weights are compiled.
		std::vector<SkinnedPartSource> m_skinnedParts;
	};

	namespace collision_recipe_read
	{
		/// @brief Outcome of ReadMeshCollisionRecipe.
		enum Type
		{
			/// @brief The mesh has no recipe chunk.
			Absent,
			/// @brief The recipe was read.
			Read,
			/// @brief A recipe chunk exists but could not be read.
			Corrupt
		};
	}

	/// @brief Scans a serialized mesh's top-level chunks for the editor-only collision recipe.
	/// @param reader Reader positioned at the start of the mesh file.
	/// @param out_recipe Receives the recipe when the result is Read.
	/// @return Whether the recipe was absent, read, or present but unreadable.
	collision_recipe_read::Type ReadMeshCollisionRecipe(io::Reader& reader, CollisionRecipe& out_recipe);

	/// @brief Scans a serialized mesh for the vertices and indices of its sub meshes.
	/// @details For everything that needs the geometry of a mesh on the processor: asking the graphics device for it
	///          means waiting until it has worked off all frames under way.
	/// @param reader Reader positioned at the start of the mesh file.
	/// @param out_geometry Receives one entry per sub mesh, in the order MeshDeserializer creates them.
	/// @return False for files that share vertices between sub meshes or are older than that, and for damaged ones.
	bool ReadMeshGeometry(io::Reader& reader, std::vector<MeshMergeGeometry>& out_geometry);
}
