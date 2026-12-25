// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// An account has one session and a character one user, on whichever worker. If that goes wrong, two sessions save the same
// character, or a player waits forever.

#include "catch.hpp"
#include "message_bus_fixture.h"
#include "session_numbers.h"

#include "realm_server/services/directory/directory_service.h"

#include <string>
#include <vector>

using namespace mmo;

namespace
{
	typedef std::vector<std::string> Lines;

	constexpr WorkerId OtherWorker = 2;
	constexpr uint64 Account = 7;
	constexpr uint64 Anna = 10;

	struct ClaimFixture : MessageBusFixture
	{
		SessionNumbers numbers;
		DirectoryService directory{ bus, numbers.GetRaise() };

		/// Kicks and answers, as "kick <worker>/<connection> <reason>", "open <n> yes" and "claim <n> yes".
		Lines log;

		ClaimFixture()
		{
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				bus.Handle<KickSession>(Endpoint::Worker(worker), [this, worker](Endpoint, const KickSession& message)
				{
					log.push_back("kick " + std::to_string(worker) + "/" + std::to_string(message.connection) + (message.hasReason ? " " + std::to_string(message.reason) : ""));
				});
			}
		}

		void Open(const uint64 connection, const WorkerId worker = LocalWorker, const uint64 account = Account, const uint64 verification = 0)
		{
			Ask(OpenSession{ account, connection, verification }, worker, "open " + std::to_string(connection), [](const SessionOpened& answer) { return answer.isOpen; });
		}

		void Claim(const uint64 claim, const WorkerId worker = LocalWorker, const uint64 character = Anna)
		{
			Ask(ClaimCharacter{ character, claim }, worker, "claim " + std::to_string(claim), [](const CharacterClaimed& answer) { return answer.isGranted; });
		}

		void Close(const uint64 connection, const WorkerId worker = LocalWorker) { Tell(CloseSession{ Account, connection }, worker); }
		void Release(const uint64 claim, const WorkerId worker = LocalWorker) { Tell(ReleaseCharacter{ Anna, claim }, worker); }

		template<class T>
		void Tell(T message, const WorkerId worker = LocalWorker)
		{
			bus.Send(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), std::move(message));
			Deliver();
		}

		Lines TakeLog() { return std::exchange(log, {}); }

	private:
		template<class T, class F>
		void Ask(T request, const WorkerId worker, const std::string& name, F isYes)
		{
			bus.Request(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), std::move(request),
				[this, name, isYes](const std::optional<typename T::Answer>& answer)
				{
					log.push_back(name + (!answer ? " nothing" : isYes(*answer) ? " yes" : " no"));
				});
			Deliver();
		}
	};
}

TEST_CASE_METHOD(ClaimFixture, "An account has one session", "[directory_accounts]")
{
	Open(1);
	CHECK(TakeLog() == Lines{ "open 1 yes" });

	SECTION("a newer one waits until the older one is gone")
	{
		Open(2, OtherWorker);
		CHECK(TakeLog() == Lines{ "kick 1/1 0" });
		Close(1);
		CHECK(TakeLog() == Lines{ "open 2 yes" });
	}
	SECTION("the last of three gets it")
	{
		Open(2);
		Open(3);
		CHECK(TakeLog() == Lines{ "kick 1/1 0", "open 2 no", "kick 1/2 0" });

		SECTION("in one order")
		{
			Close(2);
			CHECK(TakeLog().empty());
			Close(1);
		}
		SECTION("or the other")
		{
			Close(1);
			CHECK(TakeLog().empty());
			Close(2);
		}
		CHECK(TakeLog() == Lines{ "open 3 yes" });
	}
	SECTION("one that goes while it waits is out of the way")
	{
		Open(2);
		TakeLog();
		Close(2);
		CHECK(TakeLog() == Lines{ "open 2 no" });
		Close(1);
		CHECK(TakeLog().empty());
		Open(3);
		CHECK(TakeLog() == Lines{ "open 3 yes" });
	}
	SECTION("other accounts do not matter")
	{
		Open(2, LocalWorker, 8);
		CHECK(TakeLog() == Lines{ "open 2 yes" });
	}
	SECTION("connections of two workers can have the same number")
	{
		Open(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "kick 1/1 0" });
		Close(1);
		CHECK(TakeLog() == Lines{ "open 1 yes" });
		Close(1);
		Open(2);
		CHECK(TakeLog() == Lines{ "kick 2/1 0" });
	}
}

TEST_CASE_METHOD(ClaimFixture, "Kicking an account reaches the sessions it has now", "[directory_accounts]")
{
	Open(1);
	TakeLog();

	SECTION("with a reason")
	{
		Tell(KickAccount{ Account, true, auth::session_kick_reason::AccountBanned });
		CHECK(TakeLog() == Lines{ "kick 1/1 1" });
	}
	SECTION("without one")
	{
		Tell(KickAccount{ Account });
		CHECK(TakeLog() == Lines{ "kick 1/1" });
	}
	SECTION("once")
	{
		Tell(KickAccount{ Account });
		Tell(KickAccount{ Account });
		CHECK(TakeLog() == Lines{ "kick 1/1" });
	}

	// The session that takes over is not meant.
	Open(2);
	Close(1);
	CHECK(TakeLog() == Lines{ "open 2 yes" });

	// One that waits is.
	Open(3);
	Tell(KickAccount{ Account });
	CHECK(TakeLog() == Lines{ "kick 1/2 0", "open 3 no", "kick 1/3" });

	Tell(KickAccount{ 99 });
	Close(99);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(ClaimFixture, "A session that was verified before a kick is not opened", "[directory_accounts]")
{
	KickAccount kick{ Account, true, auth::session_kick_reason::AccountBanned };
	kick.verifiedUpTo = 2;
	Tell(kick);
	CHECK(TakeLog().empty());

	Open(1, OtherWorker, Account, 2);
	CHECK(TakeLog() == Lines{ "open 1 no", "kick 2/1 1" });

	// Later verifications and other accounts are not meant.
	Open(2, LocalWorker, 8, 1);
	CHECK(TakeLog() == Lines{ "open 2 yes" });
	Open(3, LocalWorker, Account, 3);
	CHECK(TakeLog() == Lines{ "open 3 yes" });

	// An older one that is late does not displace it.
	Open(4, LocalWorker, Account, 1);
	CHECK(TakeLog() == Lines{ "open 4 no", "kick 1/4 1" });

	// Kicks of others say nothing about verifications, and take nothing back.
	Tell(KickAccount{ Account });
	CHECK(TakeLog() == Lines{ "kick 1/3" });
	Close(3);
	Open(5, LocalWorker, Account, 2);
	CHECK(TakeLog() == Lines{ "open 5 no", "kick 1/5 1" });

	// A session without a verification is not meant.
	Open(7);
	CHECK(TakeLog() == Lines{ "open 7 yes" });
	Close(7);

	// It is forgotten a minute after the last kick, not after the first.
	now += constants::OneMinute / 2;
	Tell(kick);
	now += constants::OneMinute / 2;
	Tell(KickAccount{ 99, false, 0, 9 });
	Open(8, LocalWorker, Account, 2);
	CHECK(TakeLog() == Lines{ "open 8 no", "kick 1/8 1" });

	now += constants::OneMinute;
	Tell(KickAccount{ 99, false, 0, 9 });
	Open(6, LocalWorker, Account, 2);
	CHECK(TakeLog() == Lines{ "open 6 yes" });
}

TEST_CASE_METHOD(ClaimFixture, "A claim is granted with a number that rises", "[directory_claims]")
{
	std::vector<uint64> granted;
	const auto claim = [this, &granted](const uint64 number, const WorkerId worker)
	{
		bus.Request(Endpoint::Worker(worker), Endpoint::Service(ServiceId::Directory), ClaimCharacter{ Anna, number },
			[&granted](const std::optional<CharacterClaimed>& answer) { granted.push_back(answer->isGranted ? answer->session : 0); });
		Deliver();
	};
	numbers.numbers[Anna] = 41;
	claim(1, LocalWorker);
	claim(2, OtherWorker);
	CHECK(granted == std::vector<uint64>{ 42 });
	Release(1);
	CHECK(granted == std::vector<uint64>{ 42, 43 });
}

TEST_CASE_METHOD(ClaimFixture, "A character is granted when its number is stored", "[directory_claims]")
{
	numbers.isHeld = true;
	Claim(1);
	Claim(2, OtherWorker);
	CHECK(TakeLog().empty());

	const auto work = [this]()
	{
		numbers.Work();
		Deliver();
	};

	SECTION("one after the other")
	{
		work();
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
		Release(1);
		CHECK(TakeLog().empty());
		work();
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
	}
	SECTION("not if the claim is released meanwhile")
	{
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 1 no" });
		work();
		work();
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
		CHECK(numbers.numbers[Anna] == 2);
	}
	SECTION("not if it cannot be stored, and the next one can try")
	{
		numbers.isBroken = true;
		work();
		CHECK(TakeLog() == Lines{ "claim 1 no" });
		numbers.isBroken = false;
		Release(1);
		work();
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
	}
}

TEST_CASE_METHOD(ClaimFixture, "The accounts of a lost worker are free", "[directory_accounts]")
{
	Open(1);
	Open(1, OtherWorker, 8);
	Open(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "open 1 yes", "open 1 yes", "kick 1/1 0" });

	SECTION("for a login that waited")
	{
		directory.RemoveWorker(LocalWorker);
		Deliver();
		CHECK(TakeLog() == Lines{ "open 1 yes" });

		// The other worker's sessions stay, also those with the same number.
		Open(2, LocalWorker, 8);
		CHECK(TakeLog() == Lines{ "kick 2/1 0" });
	}
	SECTION("for a deletion that waited")
	{
		bool isClosed = false;
		bus.Request(Endpoint::Service(ServiceId::Administration), Endpoint::Service(ServiceId::Directory), CloseAccount{ Account },
			[&isClosed](const std::optional<AccountClosed>& answer) { isClosed = answer.has_value(); });
		Deliver();
		directory.RemoveWorker(LocalWorker);
		Deliver();
		CHECK_FALSE(isClosed);
		directory.RemoveWorker(OtherWorker);
		Deliver();
		CHECK(isClosed);
	}
}

TEST_CASE_METHOD(ClaimFixture, "A character has one user", "[directory_claims]")
{
	Claim(1);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });

	SECTION("the others get it one after the other")
	{
		Claim(2, OtherWorker);
		Claim(3);
		CHECK(TakeLog().empty());
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
		Release(2, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
	SECTION("who gives up is skipped")
	{
		Claim(2);
		Claim(3);
		Release(2);
		CHECK(TakeLog() == Lines{ "claim 2 no" });
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
	SECTION("only the one who has it can give it back")
	{
		Claim(3);
		Release(2);
		Release(1, OtherWorker);
		CHECK(TakeLog().empty());
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 3 yes" });

		// Again changes nothing.
		Release(1);
		Claim(4);
		CHECK(TakeLog().empty());
	}
	SECTION("claims of two workers can have the same number")
	{
		Claim(1, OtherWorker);
		CHECK(TakeLog().empty());
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
		Claim(2);
		CHECK(TakeLog().empty());
	}
	SECTION("other characters do not matter")
	{
		Claim(2, LocalWorker, 11);
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
	}
}

TEST_CASE_METHOD(ClaimFixture, "A claim that is granted too late does not keep the character", "[directory_claims]")
{
	Claim(1);
	Claim(2);
	TakeLog();

	now += DefaultRequestLimit;
	bus.Update();
	CHECK(TakeLog() == Lines{ "claim 2 nothing" });
	Release(1);
	Release(2);
	Claim(3);
	CHECK(TakeLog() == Lines{ "claim 3 yes" });
}
