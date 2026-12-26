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
		DirectoryService directory{ bus, numbers.GetRaise(), numbers.GetFindNode() };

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
				bus.Handle<KickCharacter>(Endpoint::Worker(worker), [this, worker](Endpoint, const KickCharacter& message)
				{
					log.push_back("kick character " + std::to_string(message.character) + " of " + std::to_string(worker));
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

namespace
{
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;

	/// Two workers, each linked to two nodes. Worker n and node A have link n0, with node B n1.
	struct KeptFixture : ClaimFixture
	{
		CharacterRegistry& claims = directory.GetClaims();

		KeptFixture()
		{
			claims.writeKept.connect([this](const NodeId node, const KeptStay& kept, const uint64 session)
			{
				log.push_back("write " + Describe(node, kept) + " as " + std::to_string(session));
			});
			claims.forgetKept.connect([this](const NodeId node, const KeptStay& kept) { log.push_back("forget " + Describe(node, kept)); });
			for (const WorkerId worker : { LocalWorker, OtherWorker })
			{
				claims.OnNodeLinked(NodeA, worker, worker * 10);
				claims.OnNodeLinked(NodeB, worker, worker * 10 + 1);
			}
		}

		static std::string Describe(const NodeId node, const KeptStay& kept)
		{
			return std::to_string(node) + ": " + std::to_string(kept.character) + "/" + std::to_string(kept.stay.session) + "." + std::to_string(kept.stay.number);
		}

		/// A node says what it keeps of Anna for the first worker: the session and the number of the stays.
		void Report(const NodeId node, const std::vector<CharacterStay>& stays = {})
		{
			WorkerLinkReport report{ LocalWorker, LocalWorker * 10 + node - NodeA, {} };
			for (const CharacterStay& stay : stays)
			{
				report.kept.emplace_back(Anna, stay);
			}
			claims.OnWorkerLinkLost(node, report);
			Deliver();
		}

		void Written(const NodeId node, const CharacterStay& stay)
		{
			claims.OnKeptWritten(node, { Anna, stay });
			Deliver();
		}

		void ReleaseTo(const uint64 claim, const NodeId keeper) { Tell(ReleaseCharacter{ Anna, claim, keeper, LocalWorker * 10 + keeper - NodeA }); }

		void LoseWorker(const WorkerId worker = LocalWorker)
		{
			directory.RemoveWorker(worker);
			Deliver();
		}

		void LoseNode(const NodeId node)
		{
			claims.OnNodeLost(node);
			Deliver();
		}
	};
}

TEST_CASE_METHOD(KeptFixture, "A login waits until the node has written what it kept", "[directory_claims]")
{
	Claim(1);
	Claim(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
	LoseWorker();
	Report(NodeB);
	CHECK(TakeLog().empty());

	Report(NodeA, { { 1, 1 } });
	CHECK(TakeLog() == Lines{ "write 1: 10/1.1 as 2" });

	// Others do not answer for it.
	Written(NodeB, { 1, 1 });
	Written(NodeA, { 1, 2 });
	CHECK(TakeLog().empty());
	Written(NodeA, { 1, 1 });
	CHECK(TakeLog() == Lines{ "claim 1 yes" });

	// It is granted with a number of its own, so that nothing late gets in between.
	CHECK(numbers.numbers[Anna] == 3);
	Written(NodeA, { 1, 1 });
	Claim(2, OtherWorker);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(KeptFixture, "A character nobody kept is free as soon as all nodes have reported", "[directory_claims]")
{
	Claim(1);
	SECTION("and somebody waits")
	{
		Claim(1, OtherWorker);
		TakeLog();
		LoseWorker();
		Report(NodeA);
		CHECK(TakeLog().empty());
		Report(NodeB);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("and somebody comes later")
	{
		TakeLog();
		Report(NodeB);
		LoseWorker();
		Report(NodeA);
		Claim(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("or are gone")
	{
		Claim(1, OtherWorker);
		TakeLog();
		LoseWorker();
		Report(NodeA);
		LoseNode(NodeB);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	CHECK(numbers.numbers[Anna] == 2);
}

TEST_CASE_METHOD(KeptFixture, "A lost worker waits for nothing", "[directory_claims]")
{
	Claim(1, OtherWorker);
	Claim(1);
	Claim(2);
	Claim(2, OtherWorker);
	TakeLog();
	LoseWorker();
	Release(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });

	SECTION("nor gets what was on the way to it")
	{
		Release(2, OtherWorker);
		numbers.isHeld = true;
		Claim(3);
		LoseWorker();
		Claim(3, OtherWorker);
		numbers.Work();
		numbers.Work();
		Deliver();
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
}

TEST_CASE_METHOD(KeptFixture, "Two nodes write in the order of their stays", "[directory_claims]")
{
	Claim(1);
	Claim(1, OtherWorker);
	TakeLog();
	LoseWorker();
	Report(NodeA, { { 1, 2 } });
	Report(NodeB, { { 1, 1 }, { 1, 3 } });
	CHECK(TakeLog() == Lines{ "write 2: 10/1.1 as 2" });
	Written(NodeB, { 1, 1 });
	CHECK(TakeLog() == Lines{ "write 1: 10/1.2 as 3" });
	Written(NodeA, { 1, 2 });
	CHECK(TakeLog() == Lines{ "write 2: 10/1.3 as 4" });
	Written(NodeB, { 1, 3 });
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(KeptFixture, "A node that dies while it keeps a character lets it go", "[directory_claims]")
{
	Claim(1);
	Claim(1, OtherWorker);
	TakeLog();
	LoseWorker();
	Report(NodeA, { { 1, 1 } });

	SECTION("while it writes")
	{
		Report(NodeB, { { 1, 2 } });
		CHECK(TakeLog() == Lines{ "write 1: 10/1.1 as 2" });
		LoseNode(NodeA);
		CHECK(TakeLog() == Lines{ "write 2: 10/1.2 as 3" });
		LoseNode(NodeB);
	}
	SECTION("while its turn is prepared")
	{
		numbers.isHeld = true;
		Report(NodeB);
		LoseNode(NodeA);
		CHECK(TakeLog().empty());
		numbers.Work();
		numbers.Work();
		Deliver();
	}
	SECTION("before its turn")
	{
		LoseNode(NodeA);
		Report(NodeB);
	}
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(KeptFixture, "A character given back with a keeper waits for that node, also if the report came first", "[directory_claims]")
{
	Claim(1);
	Claim(2);
	TakeLog();
	SECTION("before the report")
	{
		ReleaseTo(1, NodeA);
		CHECK(TakeLog().empty());
		Report(NodeA, { { 1, 2 } });
	}
	SECTION("after it")
	{
		Report(NodeA, { { 1, 2 } });
		CHECK(TakeLog().empty());
		ReleaseTo(1, NodeA);
	}
	CHECK(TakeLog() == Lines{ "write 1: 10/1.2 as 2" });

	// The worker lives and says it again, or not any more.
	Release(1);
	LoseWorker(OtherWorker);
	CHECK(TakeLog().empty());
	Written(NodeA, { 1, 2 });
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
}

TEST_CASE_METHOD(KeptFixture, "Only the keeper has something the worker did not get", "[directory_claims]")
{
	Claim(1);
	Claim(2);
	TakeLog();
	Report(NodeB, { { 1, 1 } });
	ReleaseTo(1, NodeA);
	CHECK(TakeLog() == Lines{ "forget 2: 10/1.1" });
	Report(NodeB, { { 1, 1 } });
	CHECK(TakeLog() == Lines{ "forget 2: 10/1.1" });
	Report(NodeA);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
}

TEST_CASE_METHOD(KeptFixture, "A character given back in order makes the nodes forget it", "[directory_claims]")
{
	Claim(1);
	TakeLog();
	SECTION("before")
	{
		Report(NodeA, { { 1, 1 }, { 1, 2 } });
		CHECK(TakeLog().empty());
		Release(1);
	}
	SECTION("after, when nobody has it")
	{
		Release(1);
		Report(NodeA, { { 1, 1 }, { 1, 2 } });
	}
	CHECK(TakeLog() == Lines{ "forget 1: 10/1.1", "forget 1: 10/1.2" });

	// Somebody else has it by now. Nothing old may be written over what it does.
	Claim(1, OtherWorker);
	Report(NodeB, { { 1, 3 } });
	CHECK(TakeLog() == Lines{ "claim 1 yes", "forget 2: 10/1.3" });
	Release(1, OtherWorker);
	CHECK(TakeLog().empty());
}

TEST_CASE_METHOD(KeptFixture, "What the database cannot do before a kept character is written", "[directory_claims]")
{
	Claim(1);
	Claim(1, OtherWorker);
	TakeLog();
	LoseWorker();
	Report(NodeB, { { 1, 2 } });

	SECTION("is tried again after a second if it was an error")
	{
		numbers.isBroken = true;
		Report(NodeA, { { 1, 1 } });
		claims.Update();
		Deliver();
		CHECK(TakeLog().empty());
		numbers.isBroken = false;
		claims.Update();
		Deliver();
		CHECK(TakeLog() == Lines{ "write 1: 10/1.1 as 2" });
		claims.Update();
		CHECK(TakeLog().empty());
	}
	SECTION("lets it go if there is no such character")
	{
		numbers.missing.insert(Anna);
		Report(NodeA, { { 1, 1 } });
		CHECK(TakeLog() == Lines{ "forget 1: 10/1.1", "forget 2: 10/1.2", "claim 1 no" });
	}
}

namespace
{
	/// The next hub. It has granted nothing yet, and the first worker has not come back.
	struct ReturnFixture : KeptFixture
	{
		static constexpr CharacterStay Stay{ 5, 2 };

		ReturnFixture()
		{
			SetNumbers(5, 5);
			claims.Gather();
		}

		/// @param played The number somebody has got the character with last.
		void SetNumbers(const uint64 number, const uint64 played)
		{
			numbers.numbers[Anna] = number;
			numbers.played[Anna] = played;
		}

		void NodeHas(const CharacterStay& stay = Stay, const NodeId node = NodeA)
		{
			claims.OnNodeCharacter(LocalWorker, { node, LocalWorker * 10 + node - NodeA }, { Anna, stay });
			Deliver();
		}

		void Keeps(const NodeId node, const CharacterStay& stay = Stay)
		{
			claims.OnKeptReturned(node, { Anna, stay });
			Deliver();
		}

		void Has(const WorkerId worker, const uint64 claim, const uint64 session)
		{
			Tell(ClaimsReturned{ { { Anna, claim, session } } }, worker);
		}

		void Open(const std::vector<NodeId>& awaited = {})
		{
			claims.Open(awaited);
			Deliver();
		}
	};
}

TEST_CASE_METHOD(ReturnFixture, "Nobody gets a character before the services are open", "[directory_claims]")
{
	Claim(1);
	CHECK(TakeLog() == Lines{ "claim 1 no" });
	Open();
	Claim(2);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
	CHECK(numbers.numbers[Anna] == 6);
}

TEST_CASE_METHOD(ReturnFixture, "A character of a worker that does not come back is saved before it is free", "[directory_claims]")
{
	const bool isReportedEarly = GENERATE(false, true);
	if (isReportedEarly)
	{
		// The node has noticed the loss before the hub said so.
		Report(NodeA, { Stay });
		CHECK(TakeLog().empty());
	}
	NodeHas();
	LoseWorker();
	Open();
	Claim(1, OtherWorker);
	if (!isReportedEarly)
	{
		CHECK(TakeLog().empty());
		Report(NodeA, { Stay });
	}
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
	CHECK(numbers.numbers[Anna] == 7);
}

TEST_CASE_METHOD(ReturnFixture, "What only a node keeps is written", "[directory_claims]")
{
	Keeps(NodeB, { 5, 3 });
	Keeps(NodeA);
	Open();
	Claim(1);
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 7" });
	Written(NodeB, { 5, 3 });
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "What is older than the last session is not written", "[directory_claims]")
{
	SetNumbers(8, 8);
	SECTION("The node keeps it") { Keeps(NodeA); }
	SECTION("The node still has the character")
	{
		NodeHas();
		Report(NodeA, { Stay });
	}
	Open();
	Claim(1);
	CHECK(TakeLog() == Lines{ "forget 1: 10/5.2", "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "A character with a claim belongs to its worker", "[directory_claims]")
{
	claims.Open();
	Claim(1, OtherWorker);
	claims.Gather();
	TakeLog();
	NodeHas();
	Keeps(NodeA);
	CHECK(TakeLog() == Lines{ "forget 1: 10/5.2" });
	Keeps(NodeB, { 6, 1 });
	Tell(ReleaseCharacter{ Anna, 1, NodeB, OtherWorker * 10 + 1 }, OtherWorker);
	CHECK(TakeLog().empty());
	Open();

	// It was given back while the hub was away, and one node had not confirmed everything.
	claims.OnWorkerLinkLost(NodeB, { OtherWorker, OtherWorker * 10 + 1, {} });
	Deliver();
	CHECK(TakeLog() == Lines{ "write 2: 10/6.1 as 7" });
}

TEST_CASE_METHOD(ReturnFixture, "A node that is lost again keeps nobody waiting", "[directory_claims]")
{
	NodeHas();
	LoseNode(NodeA);
	Open();
	Claim(1);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ClaimFixture, "The sessions of a worker that returned count", "[directory_accounts]")
{
	Tell(SessionsReturned{ { { Account, 1 }, { 8, 2 } } }, OtherWorker);
	CHECK(TakeLog().empty());
	Open(5);
	CHECK(TakeLog() == Lines{ "kick 2/1 0" });
	Close(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "open 5 yes" });

	// Should two have the same account, one of them goes.
	Tell(SessionsReturned{ { { 9, 3 } } }, OtherWorker);
	Tell(SessionsReturned{ { { 9, 6 } } });
	CHECK(TakeLog() == Lines{ "kick 1/6 0" });
	Open(7, LocalWorker, 9);
	CHECK(TakeLog() == Lines{ "kick 2/3 0" });
}

TEST_CASE_METHOD(ReturnFixture, "A character a worker reports is taken", "[directory_claims]")
{
	Has(LocalWorker, 1, 5);
	SECTION("until it is given back")
	{
		Open();
		Claim(1, OtherWorker);
		CHECK(TakeLog().empty());
		Release(1);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("also if that happens before the services are open")
	{
		Release(1);
		Open();
		Claim(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("until the nodes have written what they keep for its worker")
	{
		Open();
		LoseWorker();
		Claim(1, OtherWorker);
		Report(NodeA, { Stay });
		CHECK(TakeLog().empty());
		Report(NodeB);
		CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
		Written(NodeA, Stay);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
}

TEST_CASE_METHOD(ReturnFixture, "Of two workers with one character the later one keeps it", "[directory_claims]")
{
	const bool isLaterFirst = GENERATE(false, true);
	Has(isLaterFirst ? OtherWorker : LocalWorker, 1, isLaterFirst ? 5 : 4);
	CHECK(TakeLog().empty());
	Has(isLaterFirst ? LocalWorker : OtherWorker, 1, isLaterFirst ? 4 : 5);
	CHECK(TakeLog() == Lines{ "kick character 10 of 1" });
	Open();
	Release(1);
	Claim(2);
	CHECK(TakeLog().empty());
	Release(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "Whoever wants a character that may be on a missing node waits", "[directory_claims]")
{
	numbers.nodes[Anna] = NodeA;
	LoseWorker();
	Open({ NodeA });
	Claim(1, OtherWorker);
	CHECK(TakeLog().empty());

	SECTION("The node does not have it")
	{
		claims.OnNodeReturned(NodeA);
		Deliver();
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("Another node returns first")
	{
		claims.OnNodeReturned(NodeB);
		Deliver();
		CHECK(TakeLog().empty());
	}
	SECTION("The node does not come back")
	{
		LoseNode(NodeA);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
	}
	SECTION("The node has it")
	{
		Claim(2, OtherWorker);
		NodeHas();
		claims.OnNodeReturned(NodeA);
		Report(NodeA, { Stay });
		CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
		Written(NodeA, Stay);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
		Release(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 2 yes" });
	}
	SECTION("The node keeps something of it")
	{
		Keeps(NodeA);
		claims.OnNodeReturned(NodeA);
		Deliver();
		CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	}
	SECTION("Nobody wants it any more")
	{
		Release(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 1 no" });
		claims.OnNodeReturned(NodeA);
		Deliver();
		CHECK(TakeLog().empty());
		Claim(3);
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
	SECTION("The next one waits as well if the first has given up")
	{
		Claim(3);
		Release(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 1 no" });
		claims.OnNodeReturned(NodeA);
		Deliver();
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
	SECTION("The worker that wants it is lost")
	{
		LoseWorker(OtherWorker);
		claims.OnNodeReturned(NodeA);
		Claim(3);
		CHECK(TakeLog() == Lines{ "claim 3 yes" });
	}
}

TEST_CASE_METHOD(ReturnFixture, "The database is asked for the node only while one is missing", "[directory_claims]")
{
	SECTION("None is missing")
	{
		numbers.nodes[Anna] = NodeA;
		Open();
		Claim(1);
		CHECK(numbers.nodeQuestions == 0);
	}
	SECTION("Another one is missing")
	{
		numbers.nodes[Anna] = NodeB;
		Open({ NodeA });
		Claim(1);
		CHECK(numbers.nodeQuestions == 1);
	}
	SECTION("It has left in order")
	{
		Open({ NodeA });
		Claim(1);
		CHECK(numbers.nodeQuestions == 1);
		claims.OnNodeReturned(NodeA);
		Claim(1, OtherWorker);
		CHECK(TakeLog() == Lines{ "claim 1 yes" });
		Release(1);
		CHECK(numbers.nodeQuestions == 1);
	}
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "Nobody gets a character if the database cannot say where it is", "[directory_claims]")
{
	Open({ NodeA });
	numbers.isBroken = true;
	Claim(1);
	CHECK(TakeLog() == Lines{ "claim 1 no" });
	Release(1);
	numbers.isBroken = false;
	Claim(2);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "What the last hub had begun to have written is written", "[directory_claims]")
{
	SECTION("It was not done")
	{
		SetNumbers(6, 5);
		Keeps(NodeB, { 5, 3 });
		Keeps(NodeA);
		Open();
		CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 7" });
		Written(NodeA, Stay);
		CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 8" });
	}
	SECTION("Somebody has played since")
	{
		SetNumbers(7, 7);
		Keeps(NodeA);
		Open();
		CHECK(TakeLog() == Lines{ "forget 1: 10/5.2" });
	}
	SECTION("Another node with something of it is late")
	{
		SetNumbers(6, 5);
		Keeps(NodeB, { 5, 3 });
		Open({ NodeA });
		Claim(1);
		CHECK(TakeLog().empty());
		Keeps(NodeA);
		claims.OnNodeReturned(NodeA);
		Deliver();
		CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 7" });
	}
	SECTION("It is done before the services open")
	{
		Written(NodeA, Stay);
		Keeps(NodeA);
		Open();
		CHECK(TakeLog().empty());
	}
}

TEST_CASE_METHOD(ReturnFixture, "All nodes with something of a character are waited for", "[directory_claims]")
{
	const bool isEarlierFirst = GENERATE(true, false);
	NodeHas(isEarlierFirst ? Stay : CharacterStay{ 5, 3 }, isEarlierFirst ? NodeA : NodeB);
	NodeHas(isEarlierFirst ? CharacterStay{ 5, 3 } : Stay, isEarlierFirst ? NodeB : NodeA);
	LoseWorker();
	Open();
	Claim(1, OtherWorker);
	Report(NodeA, { Stay });
	CHECK(TakeLog().empty());
	Report(NodeB, { { 5, 3 } });
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 7" });
	Written(NodeB, { 5, 3 });
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "Of two sessions only nodes know the later one is written", "[directory_claims]")
{
	Keeps(NodeA, { 4, 1 });
	SECTION("It is kept")
	{
		Keeps(NodeB, { 5, 3 });
		CHECK(TakeLog() == Lines{ "forget 1: 10/4.1" });
		Open();
	}
	SECTION("It is told of first")
	{
		Keeps(NodeB, { 5, 3 });
		CHECK(TakeLog() == Lines{ "forget 1: 10/4.1" });
		Keeps(NodeA, { 4, 1 });
		CHECK(TakeLog() == Lines{ "forget 1: 10/4.1" });
		Open();
	}
	SECTION("The node has the character")
	{
		NodeHas({ 5, 3 }, NodeB);
		CHECK(TakeLog() == Lines{ "forget 1: 10/4.1" });
		LoseWorker();
		Open();
		Report(NodeA);
		Report(NodeB, { { 5, 3 } });
	}
	CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 6" });
}

TEST_CASE_METHOD(ReturnFixture, "The database is slower than the node that has the character", "[directory_claims]")
{
	numbers.nodes[Anna] = NodeA;
	numbers.areNodesHeld = true;
	Open({ NodeA });
	Claim(1);
	Keeps(NodeA);
	numbers.AnswerNodes();
	Deliver();
	CHECK(TakeLog().empty());
	claims.OnNodeReturned(NodeA);
	Deliver();
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "A worker that returns and is lost again before the services open keeps nobody waiting", "[directory_claims]")
{
	Has(LocalWorker, 1, 5);
	LoseWorker();
	Open();
	Report(NodeA, { Stay });
	Report(NodeB);
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	Claim(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "claim 1 yes" });
}

TEST_CASE_METHOD(ReturnFixture, "A later session does not wait for the worker of an earlier one", "[directory_claims]")
{
	NodeHas({ 4, 1 });
	Keeps(NodeB, { 5, 3 });
	LoseWorker();
	Open();
	CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 6" });
	Report(NodeA, { { 4, 1 } });
	CHECK(TakeLog() == Lines{ "forget 1: 10/4.1" });
}

TEST_CASE_METHOD(ReturnFixture, "Something of a character that turns up on another node is written", "[directory_claims]")
{
	NodeHas();
	LoseWorker();
	Open();
	Report(NodeB, { { 5, 3 } });
	Report(NodeA, { Stay });
	CHECK(TakeLog() == Lines{ "write 1: 10/5.2 as 6" });
	Written(NodeA, Stay);
	CHECK(TakeLog() == Lines{ "write 2: 10/5.3 as 7" });
}

TEST_CASE_METHOD(ReturnFixture, "A node takes no character away from a worker that has it", "[directory_claims]")
{
	Has(OtherWorker, 1, 6);
	NodeHas({ 6, 1 });
	NodeHas({ 7, 1 });
	Open();
	Claim(2);
	CHECK(TakeLog().empty());
	Release(1, OtherWorker);
	CHECK(TakeLog() == Lines{ "claim 2 yes" });
}
