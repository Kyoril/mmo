// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_common/world_entity_loader.h"

#include "base/chunk_reader.h"
#include "base/chunk_writer.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"

#include <vector>

using namespace mmo;

namespace
{
	const ChunkMagic VersionChunk = MakeChunkMagic('WVER');
	const ChunkMagic MeshChunk = MakeChunkMagic('WMSH');
	const ChunkMagic WorldModelChunk = MakeChunkMagic('WWMO');

	/// Writes the entity payload exactly like WorldEditorInstance::Save does.
	void WriteEntityPayload(io::Writer& writer, const String& asset, bool worldModel)
	{
		writer
			<< io::write<uint64>(42)
			<< io::write_dynamic_range<uint16>(asset)
			<< io::write<float>(1.0f) << io::write<float>(2.0f) << io::write<float>(3.0f)
			<< io::write<float>(1.0f) << io::write<float>(0.0f) << io::write<float>(0.0f) << io::write<float>(0.0f)
			<< io::write<float>(1.0f) << io::write<float>(1.0f) << io::write<float>(1.0f);

		if (!worldModel)
		{
			writer << io::write<uint8>(0);
		}

		writer
			<< io::write_dynamic_range<uint8>(String("Inn"))
			<< io::write_dynamic_range<uint16>(String("Buildings"));
	}

	/// Builds a version 3 placement file; kits are appended through the production writer helper.
	std::vector<char> BuildFile(bool worldModel, const std::vector<String>& kits)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		io::Writer writer(sink);

		{
			ChunkWriter chunkWriter(VersionChunk, writer);
			writer << io::write<uint32>(3);
			chunkWriter.Finish();
		}

		{
			ChunkWriter chunkWriter(worldModel ? WorldModelChunk : MeshChunk, writer);
			WriteEntityPayload(writer, worldModel ? "Models/Inn.hwmo" : "Models/Crate.hmsh", worldModel);
			chunkWriter.Finish();
		}

		WriteWorldModelKitChunk(writer, kits);
		return buffer;
	}

	bool Load(const std::vector<char>& buffer, WorldEntityLoader& loader)
	{
		io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
		io::Reader reader(source);
		return loader.Read(reader);
	}

	/// A reader that knows nothing about kits: only the version chunk and the world model chunk.
	class PlainReader final : public ChunkReader
	{
	public:
		PlainReader()
			: ChunkReader(true)
		{
			AddChunkHandler(*VersionChunk, true, *this, &PlainReader::OnVersion);
			AddChunkHandler(*WorldModelChunk, true, *this, &PlainReader::OnWorldModel);
		}

		uint64 uniqueId = 0;

	private:
		bool OnVersion(io::Reader& reader, uint32, uint32)
		{
			uint32 version = 0;
			return reader >> io::read<uint32>(version);
		}

		bool OnWorldModel(io::Reader& reader, uint32, uint32)
		{
			return reader >> io::read<uint64>(uniqueId);
		}
	};
}

TEST_CASE("World model placement without a kit chunk has no kits", "[game_common][world_entity]")
{
	const auto buffer = BuildFile(true, {});

	WorldEntityLoader loader;
	REQUIRE(Load(buffer, loader));

	const auto& entity = loader.GetEntity();
	CHECK(entity.entityType == WorldEntityType::WorldModel);
	CHECK(entity.meshName == "Models/Inn.hwmo");
	CHECK(entity.position.x == 1.0f);
	CHECK(entity.position.y == 2.0f);
	CHECK(entity.position.z == 3.0f);
	CHECK(entity.kitPaths.empty());
}

TEST_CASE("World model placement reads its kit list in order", "[game_common][world_entity]")
{
	const auto buffer = BuildFile(true, { "Kits/Inn_Base.hkit", "Kits/Harvest.hkit" });

	WorldEntityLoader loader;
	REQUIRE(Load(buffer, loader));

	const auto& entity = loader.GetEntity();
	CHECK(entity.meshName == "Models/Inn.hwmo");
	CHECK(entity.name == "Inn");
	REQUIRE(entity.kitPaths.size() == 2);
	CHECK(entity.kitPaths[0] == "Kits/Inn_Base.hkit");
	CHECK(entity.kitPaths[1] == "Kits/Harvest.hkit");
}

TEST_CASE("A reader without the kit handler still loads the building", "[game_common][world_entity]")
{
	const auto buffer = BuildFile(true, { "Kits/Inn_Base.hkit" });

	io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
	io::Reader reader(source);

	PlainReader plain;
	REQUIRE(plain.Read(reader));
	CHECK(plain.uniqueId == 42);
}

TEST_CASE("Mesh placement ignores a kit chunk", "[game_common][world_entity]")
{
	const auto buffer = BuildFile(false, { "Kits/Inn_Base.hkit" });

	WorldEntityLoader loader;
	REQUIRE(Load(buffer, loader));

	const auto& entity = loader.GetEntity();
	CHECK(entity.entityType == WorldEntityType::Mesh);
	CHECK(entity.meshName == "Models/Crate.hmsh");
	CHECK(entity.kitPaths.empty());
}

TEST_CASE("WriteWorldModelPlacement is byte-identical to the legacy inline layout", "[game_common][world_entity]")
{
	WorldEntityLoader::MapEntity entity;
	entity.entityType = WorldEntityType::WorldModel;
	entity.meshName = "Models/Inn.hwmo";
	entity.position = Vector3(1.0f, 2.0f, 3.0f);
	entity.rotation = Quaternion(1.0f, 0.0f, 0.0f, 0.0f);
	entity.scale = Vector3(1.0f, 1.0f, 1.0f);
	entity.uniqueId = 42;
	entity.name = "Inn";
	entity.category = "Buildings";

	std::vector<char> written;
	{
		io::VectorSink sink(written);
		io::Writer writer(sink);
		WriteWorldModelPlacement(writer, entity);
	}

	// The legacy layout, as WorldEditorInstance::Save wrote it before kits existed
	CHECK(written == BuildFile(true, {}));

	WorldEntityLoader loader;
	REQUIRE(Load(written, loader));
	CHECK(loader.GetEntity().uniqueId == 42);
	CHECK(loader.GetEntity().kitPaths.empty());

	entity.kitPaths = { "Kits/A.hkit", "Kits/B.hkit" };
	written.clear();
	{
		io::VectorSink sink(written);
		io::Writer writer(sink);
		WriteWorldModelPlacement(writer, entity);
	}
	WorldEntityLoader loader2;
	REQUIRE(Load(written, loader2));
	REQUIRE(loader2.GetEntity().kitPaths.size() == 2);
	CHECK(loader2.GetEntity().kitPaths[1] == "Kits/B.hkit");
	CHECK(loader2.GetEntity().name == "Inn");
	CHECK(loader2.GetEntity().category == "Buildings");
}

TEST_CASE("World model placement keeps its zone next to its kits", "[game_common][world_entity]")
{
	WorldEntityLoader::MapEntity placement;
	placement.entityType = WorldEntityType::WorldModel;
	placement.meshName = "Models/Inn.hwmo";
	placement.uniqueId = 42;
	placement.position = Vector3::Zero;
	placement.rotation = Quaternion::Identity;
	placement.scale = Vector3::UnitScale;
	placement.kitPaths = { "Kits/Inn.hkit" };

	const auto write = [&placement]()
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		io::Writer writer(sink);
		WriteWorldModelPlacement(writer, placement);
		return buffer;
	};

	const std::vector<char> withoutZone = write();
	placement.zoneId = 28;
	const std::vector<char> withZone = write();

	WorldEntityLoader loader;
	REQUIRE(Load(withZone, loader));
	CHECK(loader.GetEntity().zoneId == 28);
	CHECK(loader.GetEntity().kitPaths == placement.kitPaths);

	// Without a zone the file is the one written before zones existed, and none is made up
	CHECK(withoutZone.size() == withZone.size() - 12);
	WorldEntityLoader plainLoader;
	REQUIRE(Load(withoutZone, plainLoader));
	CHECK(plainLoader.GetEntity().zoneId == 0);
}
