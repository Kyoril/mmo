
#include "world_entity_loader.h"

#include <algorithm>
#include <random>

#include "base/chunk_writer.h"
#include "log/default_log_levels.h"

namespace mmo
{
	static ChunkMagic WorldEntityVersionChunk = MakeChunkMagic('WVER');
	static ChunkMagic WorldEntityMesh = MakeChunkMagic('WMSH');
	static ChunkMagic WorldEntityWMO = MakeChunkMagic('WWMO');
	static ChunkMagic WorldEntityKits = MakeChunkMagic('WKIT');

	static ChunkMagic WorldEntityZone = MakeChunkMagic('WZON');

	uint64 GenerateUniqueId()
	{
		// Get current time in milliseconds since epoch
		const auto now = std::chrono::system_clock::now();
		const uint64 timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();

		// Mix with random bits
		std::random_device rd;
		std::mt19937_64 gen(rd());
		std::uniform_int_distribution<uint64> dis;
		const uint64 random = dis(gen) & 0x0000FFFFFFFFFFFF;

		// Format: 16 bits from timestamp + 48 bits random
		return (timestamp & 0xFFFF) << 48 | random;
	}

	void WriteWorldModelKitChunk(io::Writer& writer, const std::vector<String>& kitPaths)
	{
		if (kitPaths.empty())
		{
			return;
		}

		const uint8 count = static_cast<uint8>(std::min<size_t>(kitPaths.size(), 255));

		ChunkWriter chunkWriter(WorldEntityKits, writer);
		writer << io::write<uint8>(count);
		for (uint8 i = 0; i < count; ++i)
		{
			writer << io::write_dynamic_range<uint16>(kitPaths[i]);
		}
		chunkWriter.Finish();
	}

	void WriteWorldModelZoneChunk(io::Writer& writer, const uint32 zoneId)
	{
		if (zoneId == 0)
		{
			return;
		}

		ChunkWriter chunkWriter(WorldEntityZone, writer);
		writer << io::write<uint32>(zoneId);
		chunkWriter.Finish();
	}

	void WriteWorldModelPlacement(io::Writer& writer, const WorldEntityLoader::MapEntity& entity)
	{
		// Version 3 supports world model entities
		{
			ChunkWriter chunkWriter(WorldEntityVersionChunk, writer);
			writer << io::write<uint32>(3);
			chunkWriter.Finish();
		}

		{
			ChunkWriter chunkWriter(WorldEntityWMO, writer);
			writer
				<< io::write<uint64>(entity.uniqueId)
				<< io::write_dynamic_range<uint16>(entity.meshName)
				<< io::write<float>(entity.position.x)
				<< io::write<float>(entity.position.y)
				<< io::write<float>(entity.position.z)
				<< io::write<float>(entity.rotation.w)
				<< io::write<float>(entity.rotation.x)
				<< io::write<float>(entity.rotation.y)
				<< io::write<float>(entity.rotation.z)
				<< io::write<float>(entity.scale.x)
				<< io::write<float>(entity.scale.y)
				<< io::write<float>(entity.scale.z)
				<< io::write_dynamic_range<uint8>(entity.name)
				<< io::write_dynamic_range<uint16>(entity.category);
			chunkWriter.Finish();
		}

		WriteWorldModelKitChunk(writer, entity.kitPaths);
		WriteWorldModelZoneChunk(writer, entity.zoneId);
	}

	WorldEntityLoader::WorldEntityLoader()
	{
		m_ignoreUnhandledChunks = true;

		AddChunkHandler(*WorldEntityVersionChunk, true, *this, &WorldEntityLoader::OnVersionChunk);
	}

	bool WorldEntityLoader::OnVersionChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		RemoveChunkHandler(*WorldEntityVersionChunk);
		if (!(reader >> io::read<uint32>(m_version)))
		{
			ELOG("Failed to read world entity version");
			return false;
		}

		if (m_version < 0x00001 || m_version > 0x00003)
		{
			ELOG("Unsupported world entity version " << m_version);
			return false;
		}

		AddChunkHandler(*WorldEntityMesh, true, *this, &WorldEntityLoader::OnEntityMeshChunk);
		AddChunkHandler(*WorldEntityWMO, true, *this, &WorldEntityLoader::OnWorldModelChunk);
		return reader;
	}

	bool WorldEntityLoader::OnEntityMeshChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *WorldEntityMesh);

		RemoveChunkHandler(*WorldEntityMesh);
		RemoveChunkHandler(*WorldEntityWMO);

		m_entity.entityType = WorldEntityType::Mesh;

		if (!(reader
			>> io::read<uint64>(m_entity.uniqueId)
			>> io::read_container<uint16>(m_entity.meshName)
			>> io::read<float>(m_entity.position.x)
			>> io::read<float>(m_entity.position.y)
			>> io::read<float>(m_entity.position.z)
			>> io::read<float>(m_entity.rotation.w)
			>> io::read<float>(m_entity.rotation.x)
			>> io::read<float>(m_entity.rotation.y)
			>> io::read<float>(m_entity.rotation.z)
			>> io::read<float>(m_entity.scale.x)
			>> io::read<float>(m_entity.scale.y)
			>> io::read<float>(m_entity.scale.z)
		))
		{
			ELOG("Failed to read map entity chunk content, unexpected end of file!");
			return false;
		}

		uint8 numMaterialOverrides;
		if (!(reader >> io::read<uint8>(numMaterialOverrides)))
		{
			ELOG("Failed to read material override count for map entity chunk, unexpected end of file!");
			return false;
		}

		m_entity.materialOverrides.resize(numMaterialOverrides);
		for (uint8 i = 0; i < numMaterialOverrides; ++i)
		{
			if (!(reader >> io::read<uint8>(m_entity.materialOverrides[i].materialIndex) >> io::read_container<uint16>(m_entity.materialOverrides[i].materialName)))
			{
				ELOG("Failed to read material override for map entity chunk, unexpected end of file!");
				return false;
			}
		}

		if (m_entity.uniqueId == 0)
		{
			m_entity.uniqueId = GenerateUniqueId();
		}

		if (m_version > 0x00001)
		{
			if (!(reader >> io::read_container<uint8>(m_entity.name)))
			{
				ELOG("Failed to read map entity name, unexpected end of file!");
				return false;
			}

			if (!(reader >> io::read_container<uint16>(m_entity.category)))
			{
				ELOG("Failed to read map entity category, unexpected end of file!");
				return false;
			}
		}
		else
		{
			m_entity.name.clear();
			m_entity.category.clear();
		}

		return reader;
	}

	bool WorldEntityLoader::OnWorldModelChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *WorldEntityWMO);

		RemoveChunkHandler(*WorldEntityMesh);
		RemoveChunkHandler(*WorldEntityWMO);

		m_entity.entityType = WorldEntityType::WorldModel;

		if (!(reader
			>> io::read<uint64>(m_entity.uniqueId)
			>> io::read_container<uint16>(m_entity.meshName)
			>> io::read<float>(m_entity.position.x)
			>> io::read<float>(m_entity.position.y)
			>> io::read<float>(m_entity.position.z)
			>> io::read<float>(m_entity.rotation.w)
			>> io::read<float>(m_entity.rotation.x)
			>> io::read<float>(m_entity.rotation.y)
			>> io::read<float>(m_entity.rotation.z)
			>> io::read<float>(m_entity.scale.x)
			>> io::read<float>(m_entity.scale.y)
			>> io::read<float>(m_entity.scale.z)
		))
		{
			ELOG("Failed to read world model chunk content, unexpected end of file!");
			return false;
		}

		if (m_entity.uniqueId == 0)
		{
			m_entity.uniqueId = GenerateUniqueId();
		}

		// Read name and category (available from version 3+)
		if (m_version >= 0x00003)
		{
			if (!(reader >> io::read_container<uint8>(m_entity.name)))
			{
				ELOG("Failed to read world model entity name, unexpected end of file!");
				return false;
			}

			if (!(reader >> io::read_container<uint16>(m_entity.category)))
			{
				ELOG("Failed to read world model entity category, unexpected end of file!");
				return false;
			}
		}
		else
		{
			m_entity.name.clear();
			m_entity.category.clear();
		}

		// World models don't have material overrides
		m_entity.materialOverrides.clear();

		// The prop kit list and the zone are optional chunks following this one
		m_entity.kitPaths.clear();
		m_entity.zoneId = 0;
		AddChunkHandler(*WorldEntityKits, false, *this, &WorldEntityLoader::OnKitChunk);
		AddChunkHandler(*WorldEntityZone, false, *this, &WorldEntityLoader::OnZoneChunk);

		return reader;
	}

	bool WorldEntityLoader::OnZoneChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *WorldEntityZone);

		RemoveChunkHandler(*WorldEntityZone);

		if (!(reader >> io::read<uint32>(m_entity.zoneId)))
		{
			ELOG("Failed to read world model zone, unexpected end of file!");
			return false;
		}

		return reader;
	}

	bool WorldEntityLoader::OnKitChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *WorldEntityKits);

		RemoveChunkHandler(*WorldEntityKits);

		uint8 count = 0;
		if (!(reader >> io::read<uint8>(count)))
		{
			ELOG("Failed to read world model kit count, unexpected end of file!");
			return false;
		}

		m_entity.kitPaths.resize(count);
		for (uint8 i = 0; i < count; ++i)
		{
			if (!(reader >> io::read_container<uint16>(m_entity.kitPaths[i])))
			{
				ELOG("Failed to read world model kit path, unexpected end of file!");
				return false;
			}
		}

		return reader;
	}
}
