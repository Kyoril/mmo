// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// What a world node saves of a character, from the content of the packet to the call of the database.

#include "catch.hpp"

#include "mock_databases.h"

#include "realm_server/sessions/character_writer.h"
#include "realm_server/sessions/kept_saves_writer.h"

#include "asio/io_service.hpp"
#include "auth_protocol/auth_protocol.h"
#include "binary_io/container_source.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "game_server/objects/game_player_s.h"
#include "proto_data/project.h"

#include <functional>
#include <set>
#include <stdexcept>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint64 Anna = 11;
	constexpr uint64 Session = 7;

	struct RecordingDatabase final : ICharacterSaveDatabase
	{
		struct Call
		{
			String what;
			uint64 character;
			uint64 session;
			bool operator==(const Call&) const = default;
		};
		std::vector<Call> calls;
		CharacterSave character;
		std::vector<ItemData> items;
		std::vector<uint16> slots;
		uint32 quest = 0;
		QuestStatusData questData;
		SaveResult result = SaveResult::Written;
		bool isThrowing = false;

		SaveResult Record(const char* what, const uint64 characterId, const uint64 session)
		{
			calls.push_back({ what, characterId, session });
			if (isThrowing)
			{
				throw std::runtime_error("connection lost");
			}
			return result;
		}

		SaveResult SaveCharacter(uint64 characterId, uint64 session, const CharacterSave& save) override
		{
			character = save;
			return Record("character", characterId, session);
		}
		SaveResult SaveInventoryItems(uint64 characterId, uint64 session, const std::vector<ItemData>& saved) override
		{
			items = saved;
			return Record("inventory", characterId, session);
		}
		SaveResult DeleteInventoryItems(uint64 characterId, uint64 session, const std::vector<uint16>& removed) override
		{
			slots = removed;
			return Record("removal", characterId, session);
		}
		SaveResult SetQuestData(uint64 characterId, uint64 session, uint32 questId, const QuestStatusData& data) override
		{
			quest = questId;
			questData = data;
			return Record("quest", characterId, session);
		}
		SaveResult SetCharacterActionButtons(uint64 characterId, uint64 session, uint32, const ActionButtons&) override
		{
			return Record("buttons", characterId, session);
		}
	};

	struct WriterFixture
	{
		using Calls = std::vector<RecordingDatabase::Call>;

		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		RecordingDatabase database;
		std::vector<std::function<void()>> work;
		AsyncCharacterSaveDatabase asyncDatabase{
			[this](const uint64 key, std::function<void(ICharacterSaveDatabase&)> request)
			{
				CHECK(key == Anna);
				work.push_back([this, request = std::move(request)]() { request(database); });
			},
			[](std::function<void()> action) { action(); } };
		CharacterWriter writer{ asyncDatabase, project, timers };
		std::vector<SaveResult> results;

		CharacterWriter::Done GetDone()
		{
			return [this](const SaveResult result) { results.push_back(result); };
		}

		/// Writes content, and hands it to a function of the writer.
		/// @param cut How many bytes are missing at the end.
		template <typename Function>
		bool Read(const std::function<void(io::Writer&)>& write, Function&& function, const size_t cut = 0)
		{
			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			io::Writer content(sink);
			write(content);
			buffer.resize(buffer.size() - cut);
			io::ContainerSource source(buffer);
			io::Reader reader(source);
			return function(reader);
		}

		void Work()
		{
			for (const auto& request : std::exchange(work, {}))
			{
				request();
			}
		}
	};

	void WriteQuestContent(io::Writer& content)
	{
		QuestStatusData data;
		data.status = quest_status::Incomplete;
		data.creatures[1] = 3;
		content << io::write<uint32>(55) << data;
	}
}

TEST_CASE_METHOD(WriterFixture, "A quest is written for its session", "[character_writer]")
{
	uint32 seen = 0;
	const auto write = [this, &seen](io::Reader& reader)
	{
		return writer.WriteQuest(Anna, Session, reader, GetDone(), [&seen](const uint32 quest, const QuestStatusData&) { seen = quest; });
	};

	SECTION("and answered when that is done")
	{
		REQUIRE(Read(WriteQuestContent, write));
		CHECK(seen == 55);
		CHECK(results.empty());
		Work();
		CHECK(results == std::vector<SaveResult>{ SaveResult::Written });
		CHECK(database.calls == Calls{ { "quest", Anna, Session } });
		CHECK(database.quest == 55);
		CHECK(database.questData.status == quest_status::Incomplete);
		CHECK(database.questData.creatures[1] == 3);
	}
	SECTION("or refused")
	{
		database.result = SaveResult::Outdated;
		REQUIRE(Read(WriteQuestContent, write));
		Work();
		CHECK(results == std::vector<SaveResult>{ SaveResult::Outdated });
	}
	SECTION("or failed, whatever the error was")
	{
		database.isThrowing = true;
		REQUIRE(Read(WriteQuestContent, write));
		Work();
		CHECK(results == std::vector<SaveResult>{ SaveResult::Failed });
	}
	SECTION("unless it is cut off")
	{
		CHECK_FALSE(Read(WriteQuestContent, write, 1));
		CHECK(seen == 0);
		CHECK(work.empty());
	}
}

TEST_CASE_METHOD(WriterFixture, "An inventory is written for its session", "[character_writer]")
{
	const auto items = [](io::Writer& content)
	{
		ItemData first;
		first.entry = 5;
		first.slot = 1;
		first.stackCount = 2;
		ItemData second = first;
		second.slot = 9;
		content << io::write<uint16>(2) << first << second;
	};
	const auto write = [this](io::Reader& reader) { return writer.WriteInventory(Anna, Session, reader, GetDone()); };

	CHECK_FALSE(Read(items, write, 1));
	CHECK(work.empty());

	REQUIRE(Read(items, write));
	Work();
	CHECK(database.calls == Calls{ { "inventory", Anna, Session } });
	REQUIRE(database.items.size() == 2);
	CHECK(database.items[0].entry == 5);
	CHECK(database.items[1].slot == 9);
	CHECK(results == std::vector<SaveResult>{ SaveResult::Written });

	const auto slots = [](io::Writer& content) { content << io::write<uint16>(2) << io::write<uint16>(3) << io::write<uint16>(4); };
	const auto remove = [this](io::Reader& reader) { return writer.WriteInventoryRemoval(Anna, Session, reader, GetDone()); };
	CHECK_FALSE(Read(slots, remove, 1));
	CHECK(work.empty());
	REQUIRE(Read(slots, remove));
	Work();
	CHECK(database.calls.back() == RecordingDatabase::Call{ "removal", Anna, Session });
	CHECK(database.slots == std::vector<uint16>{ 3, 4 });
}

TEST_CASE_METHOD(WriterFixture, "A character is written at once for its session", "[character_writer]")
{
	GamePlayerS player(project, timers);
	player.Initialize();
	player.Set<uint32>(object_fields::Class, 3);
	player.Set<uint32>(object_fields::Level, 6);
	player.Set<uint32>(object_fields::Money, 120);
	player.Set<uint32>(object_fields::ExtraBagSlotCount, 2);
	player.Set<uint32>(object_fields::RealmBagSlotCount, 3);
	player.Set<uint32>(object_fields::LootToRealmBags, 1);
	const auto content = [&player](io::Writer& writer) { writer << io::write<uint32>(2) << InstanceId() << io::write<uint32>(460) << player; };

	std::vector<CharacterClassData> known;
	uint32 seenTime = 0;
	const auto write = [this, &known, &seenTime](io::Reader& reader)
	{
		return writer.WriteCharacter(Anna, Session, reader, GetDone(), [&](uint32, const InstanceId&, const uint32 timePlayed, const GamePlayerS&)
		{
			seenTime = timePlayed;
			return known;
		});
	};

	SECTION("with everything in it")
	{
		REQUIRE(Read(content, write));
		Work();
		CHECK(seenTime == 460);
		CHECK(database.calls == Calls{ { "character", Anna, Session } });
		CHECK(database.character.map == 2);
		CHECK(database.character.timePlayed == 460);
		CHECK(database.character.level == 6);
		CHECK(database.character.money == 120);
		CHECK(database.character.extraBagSlots == 2);
		CHECK(database.character.realmBagSlots == 3);
		CHECK(database.character.lootToRealmBags);
		CHECK(database.character.activeClass == 3);
		CHECK(results == std::vector<SaveResult>{ SaveResult::Written });

		// Without a list of classes there is still the one it plays.
		REQUIRE(database.character.classes.size() == 1);
		CHECK(database.character.classes[0].classId == 3);
	}
	SECTION("with the classes the session knows")
	{
		known.resize(2);
		known[0].classId = 3;
		known[1].classId = 4;
		REQUIRE(Read(content, write));
		Work();
		REQUIRE(database.character.classes.size() == 2);
		CHECK(database.character.classes[1].classId == 4);
	}
	SECTION("unless it is cut off")
	{
		// Not by a byte: what was added last may be missing in the data of an older node.
		CHECK_FALSE(Read(content, write, 500));
		CHECK(seenTime == 0);
		CHECK(work.empty());
	}
}

namespace
{
	/// Remembers the drafts it has written, like the real one.
	struct RecordingMailDatabase final : IMailDatabase
	{
		static constexpr uint64 Berta = 12;

		std::vector<String> calls;
		std::set<uint64> known;
		bool isThrowing = false;
		bool canReturn = true;
		MailDraft last;

		MailCreationResult Write(const MailDraft& draft, const uint64 recipient)
		{
			last = draft;
			known.insert(draft.id);
			return { mail_result::Ok, 1, recipient };
		}

		MailCreationResult CreateMail(const MailDraft& draft) override
		{
			calls.push_back("mail " + draft.subject);
			if (isThrowing)
			{
				throw std::runtime_error("connection lost");
			}
			if (known.contains(draft.id))
			{
				return { mail_result::Ok, 0, draft.recipientName == "Berta" ? Berta : 0 };
			}
			if (draft.recipientName != "Berta")
			{
				return { mail_result::RecipientNotFound };
			}
			return Write(draft, Berta);
		}
		MailCreationResult ReturnMail(const MailDraft& draft) override
		{
			calls.push_back("return " + draft.subject);
			return canReturn ? Write(draft, draft.senderGuid) : MailCreationResult();
		}
		bool DeleteOldMailDrafts(uint64) override { return true; }
		std::optional<std::vector<MailInfo>> GetMailList(uint64) override { return std::nullopt; }
		std::optional<uint32> GetUnreadMailCount(uint64) override { return std::nullopt; }
		std::optional<uint32> TakeMailMoney(uint64, uint64) override { return std::nullopt; }
		std::optional<MailAttachment> TakeMailItem(uint64, uint64, uint64) override { return std::nullopt; }
		void RestoreMailItem(uint64, const MailAttachment&) override {}
		bool DeleteMail(uint64, uint64) override { return false; }
		void MarkMailRead(uint64, uint64) override {}
	};

	struct KeptWriterFixture : WriterFixture
	{
		MockPetDatabase petDatabase;
		AsyncPetDatabase asyncPets{
			[this](const uint64 key, std::function<void(IPetDatabase&)> request)
			{
				CHECK(key == Anna);
				work.push_back([this, request = std::move(request)]() { request(petDatabase); });
			},
			[](std::function<void()> action) { action(); } };
		RecordingMailDatabase mailDatabase;
		AsyncMailDatabase asyncMails{
			[this](const uint64 key, std::function<void(IMailDatabase&)> request)
			{
				CHECK(key == Anna);
				work.push_back([this, request = std::move(request)]() { request(mailDatabase); });
			},
			[](std::function<void()> action) { action(); } };
		std::vector<uint64> notified;
		KeptSavesWriter keptWriter{ writer, asyncPets, asyncMails, [this](const uint64 character) { notified.push_back(character); } };
		uint32 finished = 0;

		static KeptSaves::Save Make(const uint8 opCode, const std::function<void(io::Writer&)>& write)
		{
			KeptSaves::Save save{ opCode, {} };
			io::VectorSink sink(save.content);
			io::Writer content(sink);
			write(content);
			return save;
		}

		void Write(std::vector<KeptSaves::Save> saves)
		{
			keptWriter.Write({ { Anna, { Session - 1, 1 } }, Session, std::move(saves) }, [this]() { ++finished; });
		}
	};
}

TEST_CASE_METHOD(KeptWriterFixture, "What a node kept is written in its order, and answered at the end", "[character_writer]")
{
	const auto quest = Make(auth::world_realm_packet::QuestData, WriteQuestContent);
	const auto removal = Make(auth::world_realm_packet::DeleteInventoryItems, [](io::Writer& content) { content << io::write<uint16>(1) << io::write<uint16>(4); });

	SECTION("with the new number")
	{
		Write({ quest, removal });
		CHECK(finished == 0);
		Work();
		CHECK(database.calls == Calls{ { "quest", Anna, Session }, { "removal", Anna, Session } });
		CHECK(finished == 1);
	}
	SECTION("all again if the database fails, because a removal must not come before what it follows")
	{
		database.isThrowing = true;
		Write({ quest, removal });
		Work();
		CHECK(database.calls.size() == 2);
		CHECK(finished == 0);

		database.isThrowing = false;
		database.calls.clear();
		CHECK(work.empty());
		keptWriter.Update();
		Work();
		CHECK(database.calls == Calls{ { "quest", Anna, Session }, { "removal", Anna, Session } });
		CHECK(finished == 1);
		keptWriter.Update();
		CHECK(work.empty());
	}
	SECTION("not forever, or nobody could play the character again")
	{
		database.isThrowing = true;
		Write({ quest });
		for (uint32 attempt = 1; attempt < KeptSavesWriter::MaxAttempts; ++attempt)
		{
			Work();
			REQUIRE(finished == 0);
			keptWriter.Update();
		}
		Work();
		CHECK(finished == 1);
		CHECK(database.calls.size() == KeptSavesWriter::MaxAttempts);
	}
	SECTION("also if one of them cannot be read")
	{
		KeptSaves::Save broken = quest;
		broken.content.resize(2);
		Write({ broken, { 0xFF, {} }, removal });
		Work();
		CHECK(database.calls == Calls{ { "removal", Anna, Session } });
		CHECK(finished == 1);
	}
	SECTION("also if there is nothing left")
	{
		Write({});
		CHECK(finished == 1);
	}
}

TEST_CASE_METHOD(KeptWriterFixture, "Kept pets are all pets there are", "[character_writer]")
{
	PersistentPetData pet;
	pet.dbId = 3;
	pet.name = "Rex";
	Write({ Make(auth::world_realm_packet::PetData, [&pet](io::Writer& content) { WritePersistentPets(content, { pet }); }) });
	Work();
	REQUIRE(petDatabase.saves.size() == 1);
	CHECK(petDatabase.saves[0].characterId == Anna);
	CHECK(petDatabase.saves[0].session == Session);
	CHECK(petDatabase.saves[0].pets == std::vector<PersistentPetData>{ pet });
	CHECK(petDatabase.saves[0].isComplete);
	CHECK(finished == 1);
}

TEST_CASE_METHOD(KeptWriterFixture, "A kept mail is written once", "[character_writer]")
{
	const auto makeMail = [](const uint64 id, const String& recipient, const String& subject)
	{
		MailDraft draft;
		draft.id = id;
		draft.senderName = "Anna";
		draft.recipientName = recipient;
		draft.subject = subject;
		draft.money = 70;
		draft.attachments.resize(1);
		draft.attachments[0].entry = 5;
		return Make(auth::world_realm_packet::MailDraft, [&draft](io::Writer& content) { content << draft; });
	};
	const auto removal = Make(auth::world_realm_packet::DeleteInventoryItems, [](io::Writer& content) { content << io::write<uint16>(1) << io::write<uint16>(4); });
	const auto quest = Make(auth::world_realm_packet::QuestData, WriteQuestContent);

	SECTION("in its place, and the recipient is told")
	{
		Write({ removal, makeMail(3, "Berta", "a"), quest });
		REQUIRE(work.size() == 3);
		work[0]();
		CHECK(mailDatabase.calls.empty());
		work[1]();
		CHECK(mailDatabase.calls == std::vector<String>{ "mail a" });
		CHECK(database.calls.size() == 1);
		work[2]();
		CHECK(finished == 1);
		CHECK(notified == std::vector<uint64>{ RecordingMailDatabase::Berta });
		CHECK(mailDatabase.last.id == 3);
		CHECK(mailDatabase.last.senderGuid == Anna);
		CHECK(mailDatabase.last.senderName == "Anna");
		CHECK(mailDatabase.last.money == 70);
		REQUIRE(mailDatabase.last.attachments.size() == 1);
		CHECK(mailDatabase.last.attachments[0].entry == 5);
	}
	SECTION("and its recipient told once, however often it is tried")
	{
		database.isThrowing = true;
		Write({ removal, makeMail(3, "Berta", "a") });
		Work();
		CHECK(notified.empty());
		database.isThrowing = false;
		keptWriter.Update();
		Work();
		CHECK(finished == 1);
		CHECK(mailDatabase.known.size() == 1);
		CHECK(notified == std::vector<uint64>{ RecordingMailDatabase::Berta });
	}
	SECTION("again with the rest if the database fails")
	{
		mailDatabase.isThrowing = true;
		Write({ removal, makeMail(3, "Berta", "a") });
		Work();
		CHECK(finished == 0);
		mailDatabase.isThrowing = false;
		keptWriter.Update();
		Work();
		CHECK(database.calls.size() == 2);
		CHECK(mailDatabase.calls.size() == 2);
		CHECK(finished == 1);
	}
	SECTION("to its sender if there is no recipient")
	{
		Write({ makeMail(3, "Nobody", "a") });
		Work();
		CHECK(finished == 0);
		Work();
		CHECK(mailDatabase.calls == std::vector<String>{ "mail a", "return a" });
		CHECK(mailDatabase.last.senderGuid == Anna);
		CHECK(notified == std::vector<uint64>{ Anna });
		CHECK(finished == 1);
	}
	SECTION("to its sender later if that fails")
	{
		mailDatabase.canReturn = false;
		Write({ makeMail(3, "Nobody", "a") });
		Work();
		Work();
		CHECK(finished == 0);
		CHECK(notified.empty());
		mailDatabase.canReturn = true;
		keptWriter.Update();
		Work();
		Work();
		CHECK(finished == 1);
		CHECK(notified == std::vector<uint64>{ Anna });
	}
	SECTION("unless it is cut off")
	{
		KeptSaves::Save broken = makeMail(3, "Berta", "a");
		broken.content.resize(12);
		Write({ broken });
		CHECK(work.empty());
		CHECK(finished == 1);
	}
}
