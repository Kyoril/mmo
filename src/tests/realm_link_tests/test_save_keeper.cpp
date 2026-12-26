// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// What a world node saved while a worker went down. If it is not written by somebody else, players lose what they did last.

#include "catch.hpp"

#include "binary_io/vector_sink.h"
#include "realm_link/save_keeper.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 11;
	constexpr WorkerId Lost = 1;
	constexpr CharacterStay Stay{ 5, 1 };
	constexpr uint8 Character = auth::world_realm_packet::CharacterData;
	constexpr uint8 Inventory = auth::world_realm_packet::SaveInventoryItems;

	using Lines = std::vector<std::string>;

	std::string Describe(const uint64 character, const CharacterStay& stay)
	{
		return std::to_string(character) + "/" + std::to_string(stay.session) + "." + std::to_string(stay.number);
	}

	/// Keeps a packet, to be read by the other side.
	struct Buffer
	{
		std::vector<char> content;
		io::MemorySource source;
		auth::IncomingPacket packet;

		explicit Buffer(const SaveKeeper::WritePacket& write)
		{
			io::VectorSink sink(content);
			auth::OutgoingPacket outgoing(sink);
			write(outgoing);
			source = io::MemorySource(content);
			REQUIRE(auth::IncomingPacket::Start(packet, source) == receive_state::Complete);
		}
	};

	struct KeeperFixture
	{
		/// What was sent, in readable form: "hub: ..." or "<worker>: ...".
		Lines log;
		SaveKeeper keeper{ [this](const SaveKeeper::WritePacket& write) { LogHub(write); }, [this](const WorkerId worker, const SaveKeeper::WritePacket& write) { LogWorker(worker, write); } };

		KeeperFixture() { keeper.OnWorkerLinked(Lost); }

		void LogHub(const SaveKeeper::WritePacket& write)
		{
			Buffer buffer(write);
			if (buffer.packet.GetId() == auth::world_realm_packet::WorkerLinkLost)
			{
				WorkerLinkReport report;
				REQUIRE(report.Read(buffer.packet));
				std::string line = "hub: lost " + std::to_string(report.worker) + " link " + std::to_string(report.link);
				for (const auto& [character, stay] : report.kept)
				{
					line += " " + Describe(character, stay);
				}
				log.push_back(line);
				return;
			}

			REQUIRE(buffer.packet.GetId() == auth::world_realm_packet::KeptWritten);
			KeptStay kept;
			REQUIRE(kept.Read(buffer.packet));
			log.push_back("hub: written " + Describe(kept.character, kept.stay));
		}

		void LogWorker(const WorkerId worker, const SaveKeeper::WritePacket& write)
		{
			Buffer buffer(write);
			std::string line = std::to_string(worker) + ": ";
			if (buffer.packet.GetId() != auth::world_realm_packet::KeptSaves)
			{
				log.push_back(line + "save");
				return;
			}

			KeptSaves kept;
			REQUIRE(kept.Read(buffer.packet));
			line += "write " + Describe(kept.of.character, kept.of.stay) + " as " + std::to_string(kept.session);
			for (const KeptSaves::Save& save : kept.saves)
			{
				line += " " + std::to_string(save.opCode) + "=" + std::string(save.content.begin(), save.content.end());
			}
			log.push_back(line);
		}

		uint64 Save(const std::string& content, const uint8 opCode = Character, const uint64 character = Anna, const CharacterStay& stay = Stay)
		{
			return keeper.Save(character, Lost, stay, opCode, 0, { content.begin(), content.end() });
		}

		void Order(const uint8 opCode, const uint64 character = Anna, const uint64 session = 6)
		{
			Buffer buffer([&](auth::OutgoingPacket& packet)
			{
				packet.Start(opCode);
				KeptStay{ character, Stay }.Write(packet);
				if (opCode == auth::realm_world_packet::WriteKept)
				{
					packet << io::write<uint64>(session);
				}
				packet.Finish();
			});
			CHECK(keeper.HandleHubPacket(buffer.packet) == PacketParseResult::Pass);
		}

		void Done(const WorkerId worker, const uint64 character = Anna, const uint64 session = 6)
		{
			Buffer buffer([character, session](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_world_packet::KeptSavesDone);
				KeptStay{ character, Stay }.Write(packet);
				packet << io::write<uint64>(session);
				packet.Finish();
			});
			CHECK(keeper.OnKeptSavesDone(worker, buffer.packet) == PacketParseResult::Pass);
		}

		Lines TakeLog() { return std::exchange(log, {}); }
	};

	const std::string SavedByCharacter = std::to_string(Character) + "=";
	const std::string SavedByInventory = std::to_string(Inventory) + "=";
}

TEST_CASE_METHOD(KeeperFixture, "The hub hears what is kept for a lost worker, once per stay", "[save_keeper]")
{
	const uint64 written = Save("b", Character, Berta);
	Save("a1");
	Save("i", Inventory);
	Save("a2", Character, Anna, { 5, 2 });
	CHECK(TakeLog() == Lines(4, "1: save"));
	CHECK(keeper.OnSaveDone(Berta, written) == Character);

	keeper.OnWorkerLost(Lost, 33);
	CHECK(TakeLog() == Lines{ "hub: lost 1 link 33 10/5.1 10/5.2" });
	CHECK(keeper.GetCount() == 3);
	keeper.OnWorkerLinked(2);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(KeeperFixture, "Another worker writes what was kept", "[save_keeper]")
{
	Save("c");
	Save("i", Inventory);
	Save("b", Character, Berta);
	keeper.OnWorkerLinked(2);
	keeper.OnWorkerLinked(3);
	keeper.OnWorkerLost(Lost, 33);
	TakeLog();

	Order(auth::realm_world_packet::WriteKept);
	const std::string content = " write 10/5.1 as 6 " + SavedByCharacter + "c " + SavedByInventory + "i";
	CHECK(TakeLog() == Lines{ "2:" + content });

	SECTION("and the hub hears when it is done")
	{
		Done(3);
		CHECK(TakeLog().empty());
		Done(2);
		CHECK(TakeLog() == Lines{ "hub: written 10/5.1" });
		CHECK(keeper.GetCount() == 1);
		Done(2);
		CHECK(TakeLog().empty());
	}
	SECTION("the next one, if it is lost as well")
	{
		keeper.OnWorkerLost(2, 34);
		CHECK(TakeLog() == Lines{ "hub: lost 2 link 34", "3:" + content });

		// Nobody is left. The next worker that comes takes it.
		keeper.OnWorkerLost(3, 35);
		CHECK(TakeLog() == Lines{ "hub: lost 3 link 35" });
		keeper.OnWorkerLinked(4);
		CHECK(TakeLog() == Lines{ "4:" + content });
		keeper.OnWorkerLinked(5);
		CHECK(TakeLog().empty());
	}
	SECTION("and several share the work")
	{
		Order(auth::realm_world_packet::WriteKept, Berta, 9);
		CHECK(TakeLog() == Lines{ "3: write 11/5.1 as 9 " + SavedByCharacter + "b" });
	}
}

TEST_CASE_METHOD(KeeperFixture, "What nobody needs is forgotten", "[save_keeper]")
{
	Save("c");
	Save("b", Character, Berta);
	keeper.OnWorkerLost(Lost, 33);

	SECTION("because the hub says so")
	{
		Order(auth::realm_world_packet::WriteKept);
		Order(auth::realm_world_packet::ForgetKept);
		CHECK(keeper.GetCount() == 1);
	}
	SECTION("because the realm is gone")
	{
		Order(auth::realm_world_packet::WriteKept);
		keeper.Clear();
		CHECK(keeper.GetCount() == 0);
	}

	TakeLog();
	keeper.OnWorkerLinked(2);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(KeeperFixture, "Another hub hears what is still kept for lost workers", "[save_keeper]")
{
	Save("a");
	Save("b", Character, Berta);
	CHECK(keeper.GetLeft().empty());
	Save("c", Character, Anna, { 6, 1 });
	keeper.OnWorkerLost(Lost, 33);
	const std::pair<uint64, CharacterStay> first(Anna, Stay);
	const std::pair<uint64, CharacterStay> later(Anna, { 6, 1 });
	const std::pair<uint64, CharacterStay> other(Berta, Stay);
	const auto left = keeper.GetLeft();
	REQUIRE(left.size() == 3);
	CHECK(std::ranges::find(left, later) < std::ranges::find(left, first));
	CHECK(std::ranges::find(left, first) != left.end());
	CHECK(std::ranges::find(left, other) != left.end());

	// The worker gets a new link. It confirms only what it is sent from then on.
	keeper.OnWorkerLinked(Lost);
	const uint64 fresh = Save("d", Character, Berta, { 8, 1 });
	CHECK(keeper.GetLeft().size() == 3);
	CHECK(keeper.OnSaveDone(Berta, fresh) == Character);

	// An order of the last hub goes on, and then nothing is left of it.
	Order(auth::realm_world_packet::WriteKept);
	CHECK(keeper.GetLeft().size() == 3);
	Done(Lost);
	CHECK(keeper.GetLeft().size() == 2);
	Order(auth::realm_world_packet::ForgetKept, Berta);
	CHECK(keeper.GetLeft() == std::vector{ later });
}

TEST_CASE_METHOD(KeeperFixture, "Another hub hears of characters that have left while their worker did not answer", "[save_keeper]")
{
	constexpr WorkerId Other = 2;
	constexpr uint64 Clara = 12;
	keeper.OnWorkerLinked(Other);
	keeper.Save(Anna, Lost, { 5, 2 }, Character, 0, { 'a' });
	keeper.Save(Anna, Lost, { 5, 1 }, Character, 0, { 'b' });
	keeper.Save(Berta, Lost, Stay, Character, 0, { 'c' });
	const uint64 written = keeper.Save(Clara, Lost, Stay, Character, 0, { 'd' });
	keeper.OnSaveDone(Clara, written);

	// Berta is still here.
	const NodeReport::Character here{ Berta, Lost, Stay };
	std::vector<NodeReport::Character> characters{ here };
	keeper.AddUnconfirmed(characters);
	CHECK(characters == std::vector<NodeReport::Character>{ here, { Anna, Lost, { 5, 2 } } });

	// What is kept for a lost worker is told in another way.
	keeper.OnWorkerLost(Lost, 7);
	characters.clear();
	keeper.AddUnconfirmed(characters);
	CHECK(characters.empty());
}

TEST_CASE_METHOD(KeeperFixture, "Only the last order of the hub counts as done", "[save_keeper]")
{
	Save("a");
	keeper.OnWorkerLost(Lost, 33);
	keeper.OnWorkerLinked(2);
	Order(auth::realm_world_packet::WriteKept);

	// A new hub orders it again while the worker is still at the old order, which the database refuses by now.
	Order(auth::realm_world_packet::WriteKept, Anna, 7);
	TakeLog();
	Done(2, Anna, 6);
	CHECK(TakeLog().empty());
	CHECK(keeper.GetCount() == 1);
	Done(2, Anna, 7);
	CHECK(TakeLog() == Lines{ "hub: written 10/5.1" });
}
