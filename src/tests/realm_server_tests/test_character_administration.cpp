// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A character that is changed while its world node still saves it, or while its player loads it, gets its old state back.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "pending_writes.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"
#include "realm_server/sessions/character_administration.h"

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	using Action = CharacterAction;
	using Result = CharacterChangeResult;
	using Lines = std::vector<std::string>;

	constexpr uint64 Account = 5;
	constexpr uint64 Anna = 10;

	/// Was deleted by account 5.
	constexpr uint64 Berta = 20;
	constexpr uint64 Carla = 30;
	constexpr NodeId Node = 1;

	struct MemoryCharacterDatabase final : ICharacterAdminDatabase
	{
		std::map<uint64, AdminCharacter> characters{
			{ Anna, { Anna, Account, std::nullopt, "Anna", "" } },
			{ Berta, { Berta, std::nullopt, Account, "ABCDEF", "Berta" } },
			{ Carla, { Carla, 6, std::nullopt, "Carla", "" } } };
		bool readFails = false;
		bool writeFails = false;
		Lines& log;

		explicit MemoryCharacterDatabase(Lines& log)
			: log(log)
		{
		}

		void Write(const std::string& line)
		{
			if (writeFails)
			{
				throw std::runtime_error("write failed");
			}
			log.push_back(line);
		}

		bool IsNameInUse(const uint64 characterId, const String& name) const
		{
			return std::ranges::any_of(characters, [&](const auto& entry) { return entry.first != characterId && entry.second.name == name; });
		}

		std::optional<AdminCharacter> FindCharacter(const uint64 characterId, const String& newName) override
		{
			if (readFails)
			{
				throw std::runtime_error("read failed");
			}

			const auto it = characters.find(characterId);
			if (it == characters.end())
			{
				return std::nullopt;
			}

			AdminCharacter found = it->second;
			found.isNameInUse = IsNameInUse(characterId, newName.empty() ? found.deletedName : newName);
			return found;
		}

		void SoftDeleteCharacter(const uint64 characterId) override
		{
			Write("delete " + std::to_string(characterId));
			AdminCharacter& character = characters.at(characterId);
			character.deletedAccount = std::exchange(character.account, std::nullopt);
			character.deletedName = std::exchange(character.name, "?");
		}

		bool RestoreCharacter(const uint64 characterId, const String& name) override
		{
			if (IsNameInUse(characterId, name))
			{
				return false;
			}
			Write("restore " + std::to_string(characterId) + " " + name);
			AdminCharacter& character = characters.at(characterId);
			character.account = std::exchange(character.deletedAccount, std::nullopt);
			character.name = name;
			return true;
		}

		bool RenameCharacter(const uint64 characterId, const String& name) override
		{
			if (IsNameInUse(characterId, name))
			{
				return false;
			}
			Write("rename " + std::to_string(characterId) + " " + name);
			characters.at(characterId).name = name;
			return true;
		}

		void PurgeCharacter(const uint64 characterId) override
		{
			Write("purge " + std::to_string(characterId));
			characters.erase(characterId);
		}

		CharacterPage ListCharacters(const CharacterQuery&) override { return {}; }
	};

	struct AdministrationFixture : MessageBusFixture
	{
		/// What was written, published and which session was kicked.
		Lines log;
		MemoryCharacterDatabase database{ log };
		PendingWrites writes;
		AsyncCharacterAdminDatabase asyncDatabase{
			[this](uint64, std::function<void(ICharacterAdminDatabase&)> work) { work(database); },
			[this](std::function<void()> result) { queue.push_back(std::move(result)); } };
		SessionNumbers numbers;
		DirectoryService directory{ bus, numbers.GetRaise() };
		CharacterClaims claims{ bus, writes.GetAfterWrites(), [](uint64, uint64, NodeId) {} };
		CharacterAdministration administration{ bus, claims, asyncDatabase };

		AdministrationFixture()
		{
			bus.Handle<KickSession>(bus.GetWorker(), [this](Endpoint, const KickSession& message)
			{
				log.push_back("kick " + std::to_string(message.connection) + " because " + std::to_string(message.reason));
			});
			const Endpoint listener = Endpoint::Service(ServiceId::Channels);
			bus.Subscribe<CharacterDeleted>(listener, [this](const CharacterDeleted& event) { log.push_back("deleted " + std::to_string(event.character)); });
			bus.Subscribe<CharacterRenamed>(listener, [this](const CharacterRenamed& event) { log.push_back("renamed " + std::to_string(event.character) + " " + event.name); });
		}

		void DeliverAll()
		{
			do
			{
				Deliver();
			}
			while (writes.WriteUnlessHeld());
		}

		std::shared_ptr<std::optional<Result>> Ask(ChangeCharacter order)
		{
			const auto result = std::make_shared<std::optional<Result>>();
			bus.Request(Endpoint::Rest(), bus.GetWorker(), std::move(order), [result](const std::optional<CharacterChanged>& answer)
			{
				REQUIRE_FALSE(*result);
				REQUIRE(answer);
				*result = answer->result;
			}, CharacterChangeLimit);
			DeliverAll();
			return result;
		}

		Result Change(const Action action, const uint64 character, const String& name = String(), const bool isForced = false)
		{
			const auto result = Ask({ action, character, name, static_cast<uint8>(isForced) });
			REQUIRE(*result);
			return **result;
		}

		uint64 Take(const uint64 character)
		{
			uint64 taken = 0;
			claims.Claim(character, [&taken](const std::optional<uint64> claim) { taken = claim.value_or(0); });
			DeliverAll();
			return taken;
		}

		/// Whether nobody has the character. A claim that is not ended would lock it until the realm is restarted.
		bool IsFree(const uint64 character)
		{
			const uint64 claim = Take(character);
			claims.EndUse(character, claim);
			DeliverAll();
			return claim != 0;
		}

		/// A player plays the character on a world node.
		/// @returns The claim of the session.
		uint64 Play(const uint64 character, const uint64 connection)
		{
			const Endpoint directoryEndpoint = Endpoint::Service(ServiceId::Directory);
			bus.Request(bus.GetWorker(), directoryEndpoint, OpenSession{ Account, connection }, [](const std::optional<SessionOpened>&) {});
			const uint64 claim = Take(character);
			claims.SetNode(character, Node);
			bus.Send(bus.GetWorker(), directoryEndpoint, CharacterEntered{ character, claim, { "Anna", 1, 1, 1 } });
			DeliverAll();
			return claim;
		}

		/// The session is over, and the world node has saved the character.
		void Leave(const uint64 character, const uint64 claim)
		{
			bus.Send(bus.GetWorker(), Endpoint::Service(ServiceId::Directory), CharacterLeft{ character, claim });
			claims.EndUse(character, claim);
			claims.RemoveNode(character, Node);
			DeliverAll();
		}

		Lines TakeLog() { return std::exchange(log, {}); }
	};
}

TEST_CASE_METHOD(AdministrationFixture, "A character nobody plays is changed at once", "[character_administration]")
{
	CHECK(Change(Action::Rename, Anna, "Dora") == Result::Done);
	CHECK(TakeLog() == Lines{ "rename 10 Dora", "renamed 10 Dora" });
	CHECK(IsFree(Anna));

	CHECK(Change(Action::Delete, Anna) == Result::Done);
	CHECK(TakeLog() == Lines{ "delete 10", "deleted 10" });
	CHECK(IsFree(Anna));

	CHECK(Change(Action::Restore, Anna) == Result::Done);
	CHECK(TakeLog() == Lines{ "restore 10 Dora" });
	CHECK(IsFree(Anna));

	CHECK(Change(Action::Restore, Berta, "Berta") == Result::Done);
	CHECK(Change(Action::Delete, Berta) == Result::Done);
	TakeLog();
	CHECK(Change(Action::Purge, Berta) == Result::Done);
	CHECK(TakeLog() == Lines{ "purge 20" });
	CHECK(IsFree(Berta));
}

TEST_CASE_METHOD(AdministrationFixture, "A character that is played is changed when its world node has saved it", "[character_administration]")
{
	const uint64 claim = Play(Anna, 77);
	const auto result = Ask({ Action::Rename, Anna, "Dora" });
	CHECK(TakeLog() == Lines{ "kick 77 because " + std::to_string(auth::session_kick_reason::CharacterChanged) });
	CHECK_FALSE(*result);

	// The last save of the world node is still on its way to the database.
	writes.isHeld = true;
	Leave(Anna, claim);
	CHECK(TakeLog().empty());

	writes.isHeld = false;
	DeliverAll();
	CHECK(*result == Result::Done);
	CHECK(TakeLog() == Lines{ "rename 10 Dora", "renamed 10 Dora" });
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(AdministrationFixture, "A character that does not become free is not changed", "[character_administration]")
{
	// Its player is just loading it, so nobody is kicked.
	const uint64 claim = Take(Anna);
	const auto result = Ask({ Action::Delete, Anna });
	CHECK_FALSE(*result);

	now += CharacterClaims::WaitLimit;
	bus.Update();
	DeliverAll();
	CHECK(*result == Result::Busy);
	CHECK(TakeLog().empty());

	claims.EndUse(Anna, claim);
	DeliverAll();
	CHECK(IsFree(Anna));
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(AdministrationFixture, "The second of two changes sees what the first one did", "[character_administration]")
{
	const uint64 claim = Take(Anna);
	const auto first = Ask({ Action::Delete, Anna });
	const auto second = Ask({ Action::Rename, Anna, "Dora" });
	const auto third = Ask({ Action::Purge, Anna });
	CHECK(*third == Result::NotDeleted);

	claims.EndUse(Anna, claim);
	DeliverAll();
	CHECK(*first == Result::Done);
	CHECK(*second == Result::AlreadyDeleted);
	CHECK(TakeLog() == Lines{ "delete 10", "deleted 10" });
	CHECK(IsFree(Anna));
}

TEST_CASE_METHOD(AdministrationFixture, "Changes that do not fit are refused and kick nobody", "[character_administration]")
{
	Play(Anna, 77);
	CHECK(Change(Action::Rename, Anna, "Al") == Result::InvalidName);
	CHECK(Change(Action::Rename, Anna, "") == Result::InvalidName);
	CHECK(Change(Action::Rename, Anna, "Anna2") == Result::InvalidName);
	CHECK(Change(Action::Rename, Anna, "Carla") == Result::NameInUse);
	CHECK(Change(Action::Rename, Anna, "Anna") == Result::Done);
	CHECK(Change(Action::Restore, Anna) == Result::NotDeleted);
	CHECK(Change(Action::Purge, Anna) == Result::NotDeleted);
	CHECK(Change(Action::Delete, 99) == Result::NotFound);
	CHECK(Change(Action::Delete, Berta) == Result::AlreadyDeleted);
	CHECK(Change(Action::Rename, Berta, "Dora") == Result::AlreadyDeleted);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(AdministrationFixture, "A character whose name is taken is restored with another one", "[character_administration]")
{
	REQUIRE(Change(Action::Rename, Anna, "Berta") == Result::Done);
	TakeLog();
	CHECK(Change(Action::Restore, Berta) == Result::NameInUse);
	CHECK(Change(Action::Restore, Berta, "B3rta") == Result::InvalidName);
	CHECK(TakeLog().empty());
	CHECK(Change(Action::Restore, Berta, "J\xC3\xB6rg") == Result::Done);
	CHECK(TakeLog() == Lines{ "restore 20 J\xC3\xB6rg" });
}

TEST_CASE_METHOD(AdministrationFixture, "The services forget a character before it is purged", "[character_administration]")
{
	// The database would remove the group and the guild it leads, which the services still have.
	CHECK(Change(Action::Purge, Anna, "", true) == Result::Done);
	CHECK(TakeLog() == Lines{ "deleted 10", "purge 10" });
	CHECK(Change(Action::Purge, Berta, "", true) == Result::Done);
	CHECK(TakeLog() == Lines{ "purge 20" });
}

TEST_CASE_METHOD(AdministrationFixture, "A character is free again after the database failed", "[character_administration]")
{
	database.writeFails = true;
	CHECK(Change(Action::Rename, Anna, "Dora") == Result::Failed);
	CHECK(Change(Action::Delete, Anna) == Result::Failed);
	CHECK(Change(Action::Restore, Berta) == Result::Failed);
	CHECK(Change(Action::Purge, Berta) == Result::Failed);
	CHECK(TakeLog().empty());
	CHECK(IsFree(Anna));
	CHECK(IsFree(Berta));

	database.readFails = true;
	CHECK(Change(Action::Delete, Anna) == Result::Failed);
}
