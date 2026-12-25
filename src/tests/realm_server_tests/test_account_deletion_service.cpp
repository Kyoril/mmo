// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A deletion that is skipped leaves characters nobody can reach. One that is done with the wrong list deletes characters of
// players who are still there.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/administration/account_deletion_service.h"
#include "realm_server/services/directory/directory_service.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	using Lines = std::vector<std::string>;
	using auth::AccountDeletion;
	using auth::AccountDeletionBatch;
	using auth::AccountDeletionPosition;

	constexpr AccountDeletion First{ { 1, 111 }, 70 };
	constexpr AccountDeletion Second{ { 2, 222 }, 80 };
	constexpr AccountDeletion Third{ { 3, 333 }, 90 };

	struct MemoryDeletionDatabase final : IAccountDeletionDatabase
	{
		Lines& log;
		AccountDeletionPosition progress;
		std::map<uint64, std::vector<uint64>> characters{ { 70, { 7, 8 } }, { 80, { 9 } } };
		bool fails = false;

		explicit MemoryDeletionDatabase(Lines& log)
			: log(log)
		{
		}

		void Use() const
		{
			if (fails)
			{
				throw std::runtime_error("database failed");
			}
		}

		AccountDeletionPosition GetAccountDeletionProgress() override
		{
			Use();
			return progress;
		}

		std::vector<uint64> ListCharactersOfAccount(const uint64 accountId) override
		{
			Use();
			return characters[accountId];
		}

		void FinishAccountDeletion(const AccountDeletion& deletion) override
		{
			Use();
			log.push_back("finish " + std::to_string(deletion.accountId));
			progress = deletion.position;
		}

		void ResetAccountDeletionProgress() override
		{
			Use();
			progress = {};
		}
	};

	struct DeletionFixture : MessageBusFixture
	{
		/// What the login server was asked, and what was removed.
		Lines log;
		MemoryDeletionDatabase database{ log };
		AsyncAccountDeletionDatabase asyncDatabase{
			[this](uint64, std::function<void(IAccountDeletionDatabase&)> work) { work(database); },
			[this](std::function<void()> result) { queue.push_back(std::move(result)); } };
		SessionNumbers numbers;
		DirectoryService directory{ bus, numbers.GetRaise() };

		/// The list of the login server, which answers at once unless a test holds it back.
		std::vector<AccountDeletion> list;
		bool answers = true;
		size_t batchSize = 100;
		CharacterChangeResult purgeResult = CharacterChangeResult::Done;

		AccountDeletionService service{ bus, asyncDatabase, [this](const AccountDeletionPosition& last)
		{
			log.push_back("ask " + std::to_string(last.id));
			if (answers)
			{
				queue.push_back([this, batch = MakeBatch(last)]() { service.OnReceived(batch); });
			}
			return true;
		} };

		DeletionFixture()
		{
			bus.Answer<ChangeCharacter>(bus.GetWorker(), [this](Endpoint, const ChangeCharacter& order, const std::function<void(CharacterChanged)>& answer)
			{
				CHECK(order.action == CharacterAction::Purge);
				CHECK(order.isForced != 0);
				log.push_back("purge " + std::to_string(order.character));
				answer({ purgeResult });
			});
			bus.Handle<KickSession>(bus.GetWorker(), [this](Endpoint, const KickSession& message)
			{
				log.push_back("kick " + std::to_string(message.connection) + " because " + std::to_string(message.reason));
			});
			service.Update(now);
		}

		AccountDeletionBatch MakeBatch(const AccountDeletionPosition& last) const
		{
			AccountDeletionBatch batch;
			batch.after = last;
			const auto it = std::ranges::find(list, last, &AccountDeletion::position);
			batch.isKnown = last.id == 0 || it != list.end();
			if (batch.isKnown)
			{
				const auto begin = last.id == 0 ? list.begin() : std::next(it);
				batch.entries.assign(begin, begin + std::min<size_t>(batchSize, list.end() - begin));
			}
			return batch;
		}

		void Announce()
		{
			service.OnAvailable();
			Deliver();
		}

		void PassTime(const GameTime duration)
		{
			now += duration;
			bus.Update();
			service.Update(now);
			Deliver();
		}

		template<class T>
		AccountDeletionState Ask(T request)
		{
			std::optional<AccountDeletionState> state;
			bus.Request(Endpoint::Rest(), Endpoint::Service(ServiceId::Administration), request, [&state](const std::optional<AccountDeletionsKnown>& answer)
			{
				REQUIRE(answer);
				state = answer->state;
			});
			Deliver();
			REQUIRE(state);
			return *state;
		}

		/// @returns Whether the session may stay.
		std::shared_ptr<std::optional<bool>> OpenSessionOf(const uint64 account, const uint64 connection)
		{
			const auto isOpen = std::make_shared<std::optional<bool>>();
			bus.Request(bus.GetWorker(), Endpoint::Service(ServiceId::Directory), OpenSession{ account, connection },
				[isOpen](const std::optional<SessionOpened>& answer) { *isOpen = answer && answer->isOpen; });
			Deliver();
			return isOpen;
		}

		Lines TakeLog() { return std::exchange(log, {}); }
	};
}

TEST_CASE_METHOD(DeletionFixture, "Deleted accounts are removed one after another, each finished before the next", "[account_deletion]")
{
	list = { First, Second };
	CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Working);
	Announce();
	CHECK(TakeLog() == Lines{ "ask 0", "purge 7", "purge 8", "finish 70", "purge 9", "finish 80", "ask 2" });
	CHECK(database.progress == Second.position);
	CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Done);

	list.push_back(Third);
	Announce();
	CHECK(TakeLog() == Lines{ "ask 2", "finish 90", "ask 3" });
}

TEST_CASE_METHOD(DeletionFixture, "More deletions than one answer holds are asked for in turn", "[account_deletion]")
{
	list = { First, Second, Third };
	batchSize = 1;
	Announce();
	CHECK(TakeLog() == Lines{ "ask 0", "purge 7", "purge 8", "finish 70", "ask 1", "purge 9", "finish 80", "ask 2", "finish 90", "ask 3" });
}

TEST_CASE_METHOD(DeletionFixture, "A deletion that fails is tried again and holds up the others", "[account_deletion]")
{
	list = { First, Second };

	SECTION("A character is not free")
	{
		purgeResult = CharacterChangeResult::Busy;
		Announce();
		CHECK(TakeLog() == Lines{ "ask 0", "purge 7" });

		PassTime(AccountDeletionService::RetryDelay - 1);
		CHECK(TakeLog().empty());

		// It was gone already, which is as good.
		purgeResult = CharacterChangeResult::NotFound;
		PassTime(1);
		CHECK(TakeLog() == Lines{ "purge 7", "purge 8", "finish 70", "purge 9", "finish 80", "ask 2" });
	}
	SECTION("The database fails")
	{
		database.fails = true;
		Announce();
		CHECK(TakeLog().empty());
		CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Working);

		database.fails = false;
		PassTime(AccountDeletionService::RetryDelay);
		CHECK(TakeLog() == Lines{ "ask 0", "purge 7", "purge 8", "finish 70", "purge 9", "finish 80", "ask 2" });
	}
	SECTION("The connection to the login server is lost before it answers")
	{
		answers = false;
		Announce();
		CHECK(TakeLog() == Lines{ "ask 0" });
		answers = true;
		PassTime(AccountDeletionService::RetryDelay);
		CHECK(database.progress == Second.position);
	}
}

TEST_CASE_METHOD(DeletionFixture, "Answers that come late or twice do no harm", "[account_deletion]")
{
	list = { First };
	Announce();
	TakeLog();

	service.OnReceived({ {}, true, { First } });
	Deliver();
	CHECK(TakeLog().empty());

	// Two questions at once: the first answer is empty, the second one is not.
	answers = false;
	service.OnAvailable();
	service.OnAvailable();
	CHECK(TakeLog() == Lines{ "ask 1", "ask 1" });
	service.OnReceived({ First.position, true, {} });
	service.OnReceived({ First.position, true, { Second } });
	service.OnReceived({ First.position, true, { Second } });
	Deliver();
	CHECK(TakeLog() == Lines{ "purge 9", "finish 80", "ask 2" });
}

TEST_CASE_METHOD(DeletionFixture, "With another login database, nothing is deleted until somebody decides", "[account_deletion]")
{
	// Same id, other token: the list was started anew from a backup.
	database.progress = { 1, 999 };
	list = { First, Second };
	Announce();
	CHECK(TakeLog() == Lines{ "ask 1" });
	CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Blocked);

	Announce();
	PassTime(AccountDeletionService::RetryDelay);
	CHECK(TakeLog() == Lines{ "ask 1" });
	CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Blocked);

	SECTION("The admin starts from the beginning")
	{
		CHECK(Ask(RestartAccountDeletions()) != AccountDeletionState::Blocked);
		CHECK(TakeLog() == Lines{ "ask 0", "purge 7", "purge 8", "finish 70", "purge 9", "finish 80", "ask 2" });
		CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Done);

		// Only when it is blocked.
		CHECK(Ask(RestartAccountDeletions()) == AccountDeletionState::Done);
		CHECK(TakeLog().empty());
	}
	SECTION("The right database is back")
	{
		list.front().position.token = 999;
		Announce();
		CHECK(database.progress == Second.position);
		CHECK(Ask(AskAccountDeletions()) == AccountDeletionState::Done);
	}
}

TEST_CASE_METHOD(DeletionFixture, "The sessions of a deleted account go before its characters, and no new one comes", "[account_deletion]")
{
	list = { First };
	CHECK(*OpenSessionOf(First.accountId, 5) == true);
	Announce();
	CHECK(TakeLog() == Lines{ "ask 0", "kick 5 because " + std::to_string(auth::session_kick_reason::AccountDeleted) });

	// A login that was confirmed just before the account was deleted.
	CHECK(*OpenSessionOf(First.accountId, 6) == false);
	CHECK(TakeLog() == Lines{ "kick 6 because " + std::to_string(auth::session_kick_reason::AccountDeleted) });

	bus.Send(bus.GetWorker(), Endpoint::Service(ServiceId::Directory), CloseSession{ First.accountId, 5 });
	Deliver();
	CHECK(TakeLog() == Lines{ "purge 7", "purge 8", "finish 70", "ask 1" });

	CHECK(*OpenSessionOf(First.accountId, 7) == false);
	CHECK(*OpenSessionOf(Second.accountId, 8) == true);
}
