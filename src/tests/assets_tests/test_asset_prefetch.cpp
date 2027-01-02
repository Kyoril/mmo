// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "assets/shared_memory_stream.h"

#include <fstream>
#include <iterator>

using namespace mmo;

namespace
{
	/// An asset root in the temp directory holding a world entity that references a mesh, which references
	/// a material, which references a texture. The registry is torn down again on destruction.
	struct PrefetchFixture
	{
		std::filesystem::path root;

		PrefetchFixture()
		{
			root = std::filesystem::temp_directory_path() / "mmo_assets_prefetch_test";
			std::filesystem::remove_all(root);

			Write("Entities/1.wobj", Prefixed("Models/Rock.hmsh"));
			Write("Models/Rock.hmsh", "mesh" + Prefixed("Models/Rock.hmat"));
			Write("Models/Rock.hmat", "material" + Prefixed("Textures/Rock.htex"));
			Write("Textures/Rock.htex", "texture");

			AssetRegistry::Initialize(root, {});
		}

		~PrefetchFixture()
		{
			AssetRegistry::Destroy();
			std::filesystem::remove_all(root);
		}

		static std::string Prefixed(const std::string& name)
		{
			return std::string(1, static_cast<char>(name.size())) + std::string(1, '\0') + name;
		}

		void Write(const std::string& name, const std::string& content) const
		{
			const auto path = root / name;
			std::filesystem::create_directories(path.parent_path());
			std::ofstream(path, std::ios::binary) << content;
		}

		void RemoveFromDisk(const std::string& name) const
		{
			std::filesystem::remove(root / name);
		}

		static std::string Read(const std::string& name)
		{
			const auto file = AssetRegistry::OpenFile(name);
			if (!file)
			{
				return "<missing>";
			}

			return { std::istreambuf_iterator<char>(*file), std::istreambuf_iterator<char>() };
		}
	};
}

TEST_CASE_METHOD(PrefetchFixture, "Prefetching a file reads everything it references, recursively", "[asset_prefetch]")
{
	AssetRegistry::PrefetchReferences("Entities/1.wobj");

	// Gone from disk, so only the prefetched copies can answer.
	RemoveFromDisk("Models/Rock.hmsh");
	RemoveFromDisk("Models/Rock.hmat");
	RemoveFromDisk("Textures/Rock.htex");

	CHECK(Read("Models/Rock.hmsh") == "mesh" + Prefixed("Models/Rock.hmat"));
	CHECK(Read("Models/Rock.hmat") == "material" + Prefixed("Textures/Rock.htex"));
	CHECK(Read("Textures/Rock.htex") == "texture");
}

TEST_CASE_METHOD(PrefetchFixture, "A prefetched copy is released by its first open", "[asset_prefetch]")
{
	AssetRegistry::Prefetch("Textures/Rock.htex");
	Write("Textures/Rock.htex", "changed");

	CHECK(Read("Textures/Rock.htex") == "texture");
	CHECK(Read("Textures/Rock.htex") == "changed");
}

TEST_CASE_METHOD(PrefetchFixture, "Files opened before are not prefetched again", "[asset_prefetch]")
{
	CHECK(Read("Textures/Rock.htex") == "texture");

	AssetRegistry::Prefetch("Textures/Rock.htex");
	Write("Textures/Rock.htex", "changed");

	CHECK(Read("Textures/Rock.htex") == "changed");
}

TEST_CASE_METHOD(PrefetchFixture, "Opened files are remembered, prefetched ones are not", "[asset_prefetch]")
{
	AssetRegistry::Prefetch("Textures/Rock.htex");
	CHECK_FALSE(AssetRegistry::WasOpened("Textures/Rock.htex"));

	Read("Textures/Rock.htex");
	CHECK(AssetRegistry::WasOpened("Textures/Rock.htex"));
	CHECK(AssetRegistry::WasOpened("Textures\\Rock.htex"));
}

TEST_CASE_METHOD(PrefetchFixture, "Cleared prefetches are read from disk again", "[asset_prefetch]")
{
	AssetRegistry::Prefetch("Textures/Rock.htex");
	AssetRegistry::ClearPrefetched();
	Write("Textures/Rock.htex", "changed");

	CHECK(Read("Textures/Rock.htex") == "changed");
}

TEST_CASE_METHOD(PrefetchFixture, "Prefetching a file that does not exist does nothing", "[asset_prefetch]")
{
	AssetRegistry::Prefetch("Textures/Missing.htex");

	CHECK(Read("Textures/Missing.htex") == "<missing>");
}

TEST_CASE("A shared memory stream reads and seeks like a file", "[asset_prefetch]")
{
	SharedMemoryStream stream(std::make_shared<const String>("0123456789"));

	char buffer[4] = {};
	stream.read(buffer, 3);
	CHECK(std::string(buffer, 3) == "012");
	CHECK(stream.tellg() == 3);

	stream.seekg(7, std::ios::beg);
	stream.read(buffer, 3);
	CHECK(std::string(buffer, 3) == "789");

	stream.seekg(-4, std::ios::end);
	stream.read(buffer, 1);
	CHECK(buffer[0] == '6');

	stream.seekg(-2, std::ios::cur);
	stream.read(buffer, 1);
	CHECK(buffer[0] == '5');

	stream.read(buffer, 4);
	CHECK(stream.gcount() == 4);
	stream.read(buffer, 4);
	CHECK(stream.eof());
}

TEST_CASE_METHOD(PrefetchFixture, "A file written by the registry is not served from its prefetched copy", "[asset_prefetch]")
{
	AssetRegistry::Prefetch("Textures/Rock.htex");
	{
		const auto file = AssetRegistry::CreateNewFile("Textures/Rock.htex");
		REQUIRE(file != nullptr);
		*file << "changed";
	}

	CHECK(Read("Textures/Rock.htex") == "changed");
}

TEST_CASE_METHOD(PrefetchFixture, "Prefetching reports the files it read", "[asset_prefetch]")
{
	std::vector<std::string> prefetched;
	AssetRegistry::PrefetchReferences("Entities/1.wobj", &prefetched);
	CHECK(prefetched == std::vector<std::string>{ "Models/Rock.hmsh", "Models/Rock.hmat", "Textures/Rock.htex" });

	// Nothing is left to read.
	prefetched.clear();
	AssetRegistry::PrefetchReferences("Entities/1.wobj", &prefetched);
	CHECK(prefetched.empty());
}

TEST_CASE_METHOD(PrefetchFixture, "A consumer can take files that are read ahead", "[asset_prefetch]")
{
	std::vector<std::string> taken;
	AssetRegistry::SetPrefetchConsumer([&taken](const std::string& filename, const std::shared_ptr<const std::string>& content)
	{
		if (!filename.ends_with(".htex"))
		{
			return false;
		}

		taken.push_back(filename + "=" + *content);
		return true;
	});

	AssetRegistry::PrefetchReferences("Entities/1.wobj");
	REQUIRE(taken.size() == 1);
	CHECK(taken.front() == "Textures/Rock.htex=texture");

	// It is not read again while it waits for its use, nor after that
	AssetRegistry::Prefetch("Textures/Rock.htex");
	CHECK(taken.size() == 1);
	CHECK_FALSE(AssetRegistry::WasOpened("Textures/Rock.htex"));

	SECTION("The result is used")
	{
		AssetRegistry::MarkOpened("Textures\\Rock.htex");
		CHECK(AssetRegistry::WasOpened("Textures/Rock.htex"));
		AssetRegistry::Prefetch("Textures/Rock.htex");
		CHECK(taken.size() == 1);
	}

	SECTION("Who opens the file instead still gets its content")
	{
		CHECK(Read("Textures/Rock.htex") == "texture");
	}

	// What it did not take stays in memory
	RemoveFromDisk("Models/Rock.hmat");
	CHECK(Read("Models/Rock.hmat") == "material" + Prefixed("Textures/Rock.htex"));

	AssetRegistry::SetPrefetchConsumer(nullptr);
}
