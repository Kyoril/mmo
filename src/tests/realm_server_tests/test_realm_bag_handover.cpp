// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// All characters of an account share its realm bags. If one of them were loaded before everything of the last one is written, the
// items it moved in or out would exist twice or not at all.

#include "catch.hpp"
#include "character_claims_fixture.h"

#include "realm_server/sessions/realm_bag_handover.h"

#include <functional>
#include <memory>
#include <set>
#include <utility>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint64 Account = 7;
	constexpr uint64 Clara = 30;

	/// Stands for the column with the holder of the realm bags of the account. Answers in the loop of the process that asks.
	struct HolderColumn
	{
		const SessionNumbers& numbers;
		uint64 holder = 0;

		/// Characters that do not exist, or not on this account. They cannot get the bags.
		std::set<uint64> missing;

		int32 requests = 0;

		/// The request that fails, counted from 1.
		int32 failing = 0;

		/// Whether changes wait until Release, like those of a process that does not run.
		bool isHeld = false;
		std::vector<std::function<void()>> held;

		void Release()
		{
			isHeld = false;
			for (const std::function<void()>& work : std::exchange(held, {}))
			{
				work();
			}
		}

		[[nodiscard]] uint64 Get() const { return missing.contains(holder) ? 0 : holder; }

		[[nodiscard]] RealmBagHandover::FindHolder GetFind(MessageBusFixture& process)
		{
			return [this, &process](const uint64 account, std::function<void(std::optional<uint64>)> found)
			{
				CHECK(account == Account);
				Work(process, std::move(found), []() { return true; });
			};
		}

		[[nodiscard]] RealmBagHandover::ChangeHolder GetChange(MessageBusFixture& process)
		{
			return [this, &process](const uint64 account, const uint64 previous, const uint64 session, const uint64 next, std::function<void(std::optional<uint64>)> changed)
			{
				CHECK(account == Account);
				const auto change = [this, &process, previous, session, next, changed = std::move(changed)]()
				{
					Work(process, changed, [this, previous, session, next]()
					{
						if (previous != 0 && numbers.numbers.at(previous) != session)
						{
							return false;
						}
						if (!missing.contains(next) && (Get() == 0 || holder == previous))
						{
							holder = next;
						}
						return true;
					});
				};
				if (isHeld)
				{
					held.push_back(change);
					return;
				}
				change();
			};
		}

	private:
		void Work(MessageBusFixture& process, std::function<void(std::optional<uint64>)> done, std::function<bool()> work)
		{
			process.queue.push_back([this, &process, done = std::move(done), work = std::move(work)]()
			{
				std::optional<uint64> answer;
				if (++requests != failing && work())
				{
					answer = Get();
				}
				process.queue.push_back([done, answer]() { done(answer); });
			});
		}
	};

	struct HandoverFixture : HeldFixture
	{
		HolderColumn column{ numbers };
		RealmBagHandover handover{ claims, column.GetFind(first), column.GetChange(first) };
		RealmBagHandover otherHandover{ otherClaims, column.GetFind(second), column.GetChange(second) };

		std::shared_ptr<uint64> LogIn(RealmBagHandover& worker, const uint64 character)
		{
			const auto result = std::make_shared<uint64>(0);
			worker.Claim(Account, character, [result](const std::optional<uint64> claim)
			{
				REQUIRE(*result == 0);
				*result = claim.value_or(Refused);
			});
			CHECK(*result == 0);
			return result;
		}

		/// Logs in and puts the character on a node.
		uint64 Play(const uint64 character)
		{
			const auto result = LogIn(handover, character);
			Deliver();
			REQUIRE(IsGranted(result));
			claims.SetNode(character, NodeA);
			return *result;
		}

		[[nodiscard]] static bool IsGranted(const std::shared_ptr<uint64>& result) { return *result != 0 && *result != Refused; }
	};
}

TEST_CASE_METHOD(HandoverFixture, "The next character waits until the last one is written", "[realm_bag_handover]")
{
	const uint64 anna = Play(Anna);
	CHECK(column.holder == Anna);

	const auto berta = LogIn(handover, Berta);
	Deliver();
	CHECK(*berta == 0);

	// Waiting for one it has not taken the other: two logins could block each other.
	CHECK(IsFree(Berta));

	writes.isHeld = true;
	claims.EndUse(Anna, anna);
	Deliver();
	CHECK(*berta == 0);
	claims.RemoveNode(Anna, NodeA);
	Deliver();
	CHECK(*berta == 0);
	CHECK(column.holder == Anna);

	writes.isHeld = false;
	Deliver();
	REQUIRE(IsGranted(berta));
	CHECK(column.holder == Berta);
	CHECK(claims.GetSession(Berta));
	CHECK_FALSE(claims.GetSession(Anna));
	CHECK(IsFree(Anna));

	// Whoever had them last keeps them after the logout.
	claims.EndUse(Berta, *berta);
	Deliver();
	CHECK(column.holder == Berta);
	CHECK(claims.IsEmpty());
}

TEST_CASE_METHOD(HandoverFixture, "It also waits across workers and for what a node keeps", "[realm_bag_handover]")
{
	directory.GetClaims().OnNodeLinked(NodeA, LocalWorker, LinkA);
	const uint64 anna = Play(Anna);
	const CharacterStay stay{ *claims.GetSession(Anna), 1 };

	const auto berta = LogIn(otherHandover, Berta);
	Deliver();
	claims.OnNodeLost(NodeA, LinkA);
	claims.EndUse(Anna, anna);
	Deliver();
	CHECK(*berta == 0);

	directory.GetClaims().OnWorkerLinkLost(NodeA, { LocalWorker, LinkA, { { Anna, stay } } });
	Deliver();
	CHECK(*berta == 0);
	CHECK(column.holder == Anna);

	directory.GetClaims().OnKeptWritten(NodeA, { Anna, stay });
	Deliver();
	CHECK(IsGranted(berta));
	CHECK(column.holder == Berta);
	CHECK(otherClaims.GetSession(Berta));
	CHECK_FALSE(otherClaims.GetSession(Anna));
}

TEST_CASE_METHOD(HandoverFixture, "The same character logs in again", "[realm_bag_handover]")
{
	const uint64 first = Play(Anna);
	const auto second = LogIn(otherHandover, Anna);
	Deliver();
	CHECK(*second == 0);

	claims.EndUse(Anna, first);
	claims.RemoveNode(Anna, NodeA);
	Deliver();
	CHECK(IsGranted(second));
	CHECK(column.holder == Anna);

	// Nobody else was asked for.
	CHECK(numbers.numbers.size() == 1);
	CHECK(numbers.numbers[Anna] == 2);
}

TEST_CASE_METHOD(HandoverFixture, "A holder that no longer exists does not lock the account", "[realm_bag_handover]")
{
	column.holder = Anna;
	column.missing.insert(Anna);
	numbers.missing.insert(Anna);

	const auto berta = LogIn(handover, Berta);
	Deliver();
	CHECK(IsGranted(berta));
	CHECK(column.holder == Berta);
}

TEST_CASE_METHOD(HandoverFixture, "Two logins at the same time", "[realm_bag_handover]")
{
	uint64 anna = 0;
	SECTION("while somebody has the bags")
	{
		anna = Play(Anna);
	}
	SECTION("while somebody has them who is offline")
	{
		column.holder = Anna;
	}
	SECTION("while nobody ever had them")
	{
	}

	const auto berta = LogIn(handover, Berta);
	const auto clara = LogIn(otherHandover, Clara);
	Deliver();
	if (anna != 0)
	{
		CHECK(*berta == 0);
		CHECK(*clara == 0);
		claims.EndUse(Anna, anna);
		claims.RemoveNode(Anna, NodeA);
		Deliver();
	}

	// Only one of them is in, and it has the bags.
	const bool isBertaFirst = *berta != 0;
	REQUIRE(isBertaFirst != (*clara != 0));
	const auto& winner = isBertaFirst ? berta : clara;
	const auto& loser = isBertaFirst ? clara : berta;
	CharacterClaims& winnerClaims = isBertaFirst ? claims : otherClaims;
	REQUIRE(IsGranted(winner));
	CHECK(column.holder == (isBertaFirst ? Berta : Clara));

	winnerClaims.EndUse(isBertaFirst ? Berta : Clara, *winner);
	Deliver();
	CHECK(IsGranted(loser));
	CHECK(column.holder == (isBertaFirst ? Clara : Berta));
	CHECK(winnerClaims.IsEmpty());
}

TEST_CASE_METHOD(HandoverFixture, "Somebody takes the bags before the new holder has its character", "[realm_bag_handover]")
{
	column.holder = Anna;
	const auto admin = Ask(otherClaims, Berta);
	const auto berta = LogIn(handover, Berta);
	Deliver();
	CHECK(column.holder == Berta);
	CHECK(*berta == 0);

	// What Clara does in the meantime: it needs Berta for it, so it came before her.
	column.holder = Clara;
	otherClaims.EndUse(Berta, *admin);
	Deliver();
	CHECK(IsGranted(berta));
	CHECK(column.holder == Berta);
	CHECK(IsFree(Clara));
}

TEST_CASE_METHOD(HandoverFixture, "A worker that was given up does not take the bags away when it wakes up", "[realm_bag_handover]")
{
	column.holder = Anna;
	column.isHeld = true;
	const auto berta = LogIn(handover, Berta);
	Deliver();
	REQUIRE(claims.GetSession(Anna));
	REQUIRE(column.held.size() == 1);

	// The hub takes it for dead, and the player comes back with Anna on the other one.
	directory.GetClaims().RemoveWorker(First);
	const auto held = std::exchange(column.held, {});
	column.isHeld = false;
	const auto anna = LogIn(otherHandover, Anna);
	Deliver();
	REQUIRE(IsGranted(anna));

	column.held = held;
	column.Release();
	Deliver();
	CHECK(*berta == Refused);
	CHECK(column.holder == Anna);
	CHECK(claims.IsEmpty());
	CHECK(otherClaims.GetSession(Anna));

	// It did not try again: once each for finding the holder and the refused change, and twice for Anna.
	CHECK(column.requests == 4);
}

TEST_CASE_METHOD(HandoverFixture, "Nothing stays claimed after a failure", "[realm_bag_handover]")
{
	column.holder = Anna;
	std::shared_ptr<uint64> berta;

	SECTION("The database fails")
	{
		column.failing = GENERATE(1, 2, 3);
		berta = LogIn(handover, Berta);
		Deliver();
		CHECK(column.requests == column.failing);
	}
	SECTION("Time runs out for the last character")
	{
		const auto anna = Ask(otherClaims, Anna);
		berta = LogIn(handover, Berta);
		Deliver();
		Pass(CharacterClaims::WaitLimit - 1);
		CHECK(*berta == 0);
		Pass(1);
		CHECK(column.holder == Anna);
		otherClaims.EndUse(Anna, *anna);
	}
	SECTION("Time runs out for the new one")
	{
		const auto other = Ask(otherClaims, Berta);
		berta = LogIn(handover, Berta);
		Deliver();
		Pass(CharacterClaims::WaitLimit);
		otherClaims.EndUse(Berta, *other);
	}
	SECTION("The character does not belong to the account")
	{
		column.missing.insert(Berta);
		berta = LogIn(handover, Berta);
		Deliver();
		CHECK(column.holder == Anna);
	}

	CHECK(*berta == Refused);
	Deliver();
	CHECK(claims.IsEmpty());
	CHECK(IsFree(Anna));
	CHECK(IsFree(Berta));

	// The next attempt has what it needs.
	column.failing = 0;
	const auto clara = LogIn(otherHandover, Clara);
	Deliver();
	CHECK(IsGranted(clara));
	CHECK(column.holder == Clara);
}
