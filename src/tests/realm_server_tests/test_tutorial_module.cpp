// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The realm's TutorialModule: what an account has learned, stored per account.

#include "catch.hpp"
#include "mock_databases.h"
#include "message_bus_fixture.h"

#include "realm_server/modules/tutorial_module.h"
#include "realm_server/services/operations/motd_manager.h"
#include "realm_server/player_manager.h"

using namespace mmo;

namespace
{
	constexpr uint64 AccountId = 7;
	constexpr uint64 OtherAccountId = 8;

	/// A tutorial module whose database work runs inline, or is queued while deferWork is set.
	struct TutorialModuleFixture
	{
		MockTutorialDatabase database;
		std::vector<uint64> keys;
		bool deferWork = false;
		std::vector<std::function<void(ITutorialDatabase&)>> queuedWork;

		AsyncTutorialDatabase asyncDatabase{
			[this](uint64 key, std::function<void(ITutorialDatabase&)> work)
			{
				keys.push_back(key);
				if (deferWork)
				{
					queuedWork.push_back(std::move(work));
					return;
				}
				work(database);
			},
			[](std::function<void()> action) { action(); } };
		MockMOTDDatabase motdDatabase;
		AsyncMOTDDatabase asyncMotdDatabase{
			[this](uint64, std::function<void(IMOTDDatabase&)> work) { work(motdDatabase); },
			[](std::function<void()> action) { action(); } };
		MOTDManager motdManager{ asyncMotdDatabase };
		MessageBusFixture messages;
		PlayerManager playerManager{ 10, motdManager, messages.bus };
		TutorialModule module{ asyncDatabase, playerManager };

		void RunQueuedWork()
		{
			auto work = std::move(queuedWork);
			queuedWork.clear();
			for (auto& request : work)
			{
				request(database);
			}
		}

		std::optional<game::TutorialState> Load(const uint64 accountId, const bool introQuestRewarded = false)
		{
			std::optional<game::TutorialState> result;
			module.LoadState(accountId, introQuestRewarded, [&result](const game::TutorialState& state) { result = state; });
			return result;
		}
	};
}

TEST_CASE("An unknown account starts with the tutorial on and nothing learned", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	const auto state = fixture.Load(AccountId);
	REQUIRE(state);
	CHECK(state->enabled);
	CHECK(state->completedLessons.empty());
	CHECK_FALSE(state->introQuestRewarded);
}

TEST_CASE("The state tells whether this character has finished the first quest", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	const auto state = fixture.Load(AccountId, true);
	REQUIRE(state);
	CHECK(state->introQuestRewarded);
}

TEST_CASE("Tutorial progress belongs to one account", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	CHECK(fixture.module.CompleteLesson(AccountId, 20));
	fixture.module.SetEnabled(AccountId, false);

	const auto own = fixture.Load(AccountId);
	REQUIRE(own);
	CHECK(own->completedLessons == std::vector<uint16>{ 20 });
	CHECK_FALSE(own->enabled);

	const auto other = fixture.Load(OtherAccountId);
	REQUIRE(other);
	CHECK(other->completedLessons.empty());
	CHECK(other->enabled);
}

TEST_CASE("Lesson ids outside the allowed range never reach the database", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	CHECK_FALSE(fixture.module.CompleteLesson(AccountId, 0));
	CHECK_FALSE(fixture.module.CompleteLesson(AccountId, game::MaxTutorialLessonId + 1));
	CHECK(fixture.keys.empty());

	CHECK(fixture.module.CompleteLesson(AccountId, game::MaxTutorialLessonId));
	CHECK(fixture.keys.size() == 1);
}

TEST_CASE("Tutorial requests of an account run in the order they were made", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	fixture.deferWork = true;
	fixture.module.SetEnabled(AccountId, false);
	fixture.module.CompleteLesson(AccountId, 20);
	fixture.module.Reset(AccountId);
	fixture.module.CompleteLesson(AccountId, 21);

	std::optional<game::TutorialState> state;
	fixture.module.LoadState(AccountId, false, [&state](const game::TutorialState& loaded) { state = loaded; });
	CHECK_FALSE(state);
	CHECK(fixture.keys == std::vector<uint64>(5, AccountId));

	fixture.RunQueuedWork();
	REQUIRE(state);
	CHECK(state->enabled);
	CHECK(state->completedLessons == std::vector<uint16>{ 21 });
}

TEST_CASE("A failed load sends no tutorial state", "[tutorial_module]")
{
	TutorialModuleFixture fixture;
	fixture.database.loadFails = true;
	CHECK_FALSE(fixture.Load(AccountId));

	fixture.database.loadFails = false;
	fixture.database.loadThrows = true;
	CHECK_FALSE(fixture.Load(AccountId));
}
