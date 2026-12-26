// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "auth_protocol/auth_protocol.h"
#include "realm_link/unwritten_saves.h"

#include <string>

using namespace mmo;

namespace
{
	constexpr uint64 Anna = 11;
	constexpr uint64 Berta = 12;
	constexpr WorkerId Worker = 1;
	constexpr WorkerId OtherWorker = 2;

	constexpr uint8 Character = auth::world_realm_packet::CharacterData;
	constexpr uint8 Quest = auth::world_realm_packet::QuestData;
	constexpr uint8 Inventory = auth::world_realm_packet::SaveInventoryItems;
	constexpr uint8 Removal = auth::world_realm_packet::DeleteInventoryItems;
	constexpr uint8 Pets = auth::world_realm_packet::PetData;
	constexpr uint8 Mail = auth::world_realm_packet::MailDraft;

	struct SavesFixture
	{
		UnwrittenSaves saves;

		uint64 Add(const uint8 opCode, const String& content, const uint32 quest = 0, const uint32 stay = 1, const uint64 character = Anna, const WorkerId worker = Worker, const uint64 session = 1)
		{
			return saves.Add(character, worker, { session, stay }, opCode, quest, { content.begin(), content.end() }).number;
		}

		/// Gets the contents, one after the other.
		[[nodiscard]] String Get(const uint32 stay = 1, const uint64 character = Anna, const uint64 session = 1) const
		{
			String contents;
			for (const UnwrittenSaves::Save& save : saves.Get(character, { session, stay }))
			{
				contents += (contents.empty() ? "" : " ") + String(save.content.begin(), save.content.end());
			}
			return contents;
		}
	};
}

TEST_CASE_METHOD(SavesFixture, "A save is kept until the realm is done with it", "[unwritten_saves]")
{
	const uint64 first = Add(Character, "c1");
	const uint64 second = Add(Inventory, "i1");
	CHECK(second > first);
	CHECK(Get() == "c1 i1");
	CHECK(saves.GetCount() == 2);

	CHECK_FALSE(saves.Remove(Berta, first));
	CHECK(saves.Remove(Anna, first) == Character);
	CHECK_FALSE(saves.Remove(Anna, first));
	CHECK(Get() == "i1");
	CHECK(saves.Remove(Anna, second) == Inventory);
	CHECK(Get().empty());
	CHECK(saves.GetCount() == 0);
}

TEST_CASE_METHOD(SavesFixture, "A newer save replaces what it contains", "[unwritten_saves]")
{
	SECTION("a character and its pets the older ones")
	{
		const uint64 old = Add(Character, "c1");
		Add(Pets, "p1");
		Add(Character, "c2");
		Add(Pets, "p2");
		CHECK(Get() == "c2 p2");
		CHECK(saves.GetCount() == 2);

		// That one is written changes nothing about the newer one.
		CHECK_FALSE(saves.Remove(Anna, old));
		CHECK(Get() == "c2 p2");
	}
	SECTION("an inventory also what was removed before, but no removal replaces anything")
	{
		Add(Inventory, "i1");
		Add(Removal, "r1");
		Add(Removal, "r2");
		CHECK(Get() == "i1 r1 r2");
		Add(Inventory, "i2");
		CHECK(Get() == "i2");
		CHECK(saves.GetCount() == 1);
	}
	SECTION("but nothing replaces a mail, not even another mail")
	{
		Add(Inventory, "i1");
		Add(Character, "c1");
		const uint64 mail = Add(Mail, "m1");
		CHECK(Get() == "i1 c1 m1");
		Add(Mail, "m2");
		Add(Inventory, "i2");
		Add(Character, "c2");
		CHECK(Get() == "m1 m2 i2 c2");
		CHECK(saves.Remove(Anna, mail) == Mail);
		CHECK(Get() == "m2 i2 c2");
	}
	SECTION("a quest only itself")
	{
		Add(Quest, "a1", 5);
		Add(Quest, "b1", 6);
		Add(Quest, "a2", 5);
		CHECK(Get() == "b1 a2");
	}
}

TEST_CASE_METHOD(SavesFixture, "Stays and characters are kept apart", "[unwritten_saves]")
{
	const uint64 first = Add(Character, "c1", 0, 1);
	Add(Character, "c2", 0, 2);
	Add(Character, "other", 0, 1, Anna, OtherWorker, 2);
	Add(Character, "b", 0, 1, Berta);
	CHECK(Get(1) == "c1");
	CHECK(Get(2) == "c2");
	CHECK(Get(1, Anna, 2) == "other");
	CHECK(Get(1, Berta) == "b");

	CHECK(saves.Remove(Anna, first));
	CHECK(Get(1).empty());
	CHECK(Get(2) == "c2");

	saves.Clear();
	CHECK(saves.GetCount() == 0);
	CHECK(Get(2).empty());
}

TEST_CASE_METHOD(SavesFixture, "The stays of a worker are found, and forgotten one by one", "[unwritten_saves]")
{
	using Stays = std::vector<std::pair<uint64, CharacterStay>>;
	Add(Character, "c1", 0, 1);
	Add(Inventory, "i1", 0, 1);
	Add(Character, "c2", 0, 2);
	Add(Character, "other", 0, 1, Berta, OtherWorker, 3);
	CHECK(saves.GetStaysOf(Worker) == Stays{ { Anna, { 1, 1 } }, { Anna, { 1, 2 } } });
	CHECK(saves.GetStaysOf(OtherWorker) == Stays{ { Berta, { 3, 1 } } });

	saves.Forget(Anna, { 1, 1 });
	saves.Forget(Anna, { 1, 1 });
	saves.Forget(Berta, { 3, 2 });
	CHECK(saves.GetCount() == 2);
	CHECK(saves.GetStaysOf(Worker) == Stays{ { Anna, { 1, 2 } } });
}
