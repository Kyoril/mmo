// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/friends/friend_messages.h"
#include "realm_server/services/guilds/guild_messages.h"
#include "realm_server/services/placement/social_relations.h"

#include <map>
#include <numeric>

using namespace mmo;

namespace
{
	struct RelationFixture : MessageBusFixture
	{
		SocialRelations relations{ bus };

		void SetFriends(const uint64 character, std::vector<uint64> friends)
		{
			bus.Publish(Endpoint::Service(ServiceId::Friends), FriendsKnown{ character, std::move(friends) });
			Deliver();
		}

		void SetGuild(const uint64 guild, std::vector<uint64> characters)
		{
			bus.Publish(Endpoint::Service(ServiceId::Guilds), GuildChanged{ guild, std::move(characters) });
			Deliver();
		}

		/// Gets everybody the character has a relation to. Nobody may be visited twice.
		[[nodiscard]] std::map<uint64, SocialRelation> GetAll(const uint64 character) const
		{
			std::map<uint64, SocialRelation> all;
			relations.ForEach(character, [&all](const uint64 other, const SocialRelation relation) { REQUIRE(all.emplace(other, relation).second); });
			return all;
		}

		[[nodiscard]] SocialRelation Get(const uint64 character, const uint64 other) const
		{
			const auto all = GetAll(character);
			const auto it = all.find(other);
			return it != all.end() ? it->second : SocialRelation::None;
		}
	};
}

TEST_CASE("Strangers have no relation", "[social]")
{
	RelationFixture f;
	CHECK(f.Get(1, 2) == SocialRelation::None);
	f.SetGuild(7, { 1 });
	CHECK(f.Get(1, 2) == SocialRelation::None);
	CHECK(f.Get(2, 1) == SocialRelation::None);
	f.SetGuild(8, { 2 });
	CHECK(f.Get(1, 2) == SocialRelation::None);
}

TEST_CASE("Friendship counts for who has the friend on the list", "[social]")
{
	RelationFixture f;
	f.SetFriends(1, { 2, 3 });
	CHECK(f.Get(1, 2) == SocialRelation::Friend);
	CHECK(f.Get(1, 3) == SocialRelation::Friend);
	CHECK(f.Get(2, 1) == SocialRelation::None);

	f.SetFriends(1, { 3 });
	CHECK(f.Get(1, 2) == SocialRelation::None);
	f.SetFriends(1, {});
	CHECK(f.Get(1, 3) == SocialRelation::None);
}

TEST_CASE("Members of one guild are guild mates", "[social]")
{
	RelationFixture f;
	f.SetGuild(7, { 1, 2, 3 });
	CHECK(f.Get(1, 2) == SocialRelation::GuildMate);
	CHECK(f.Get(2, 1) == SocialRelation::GuildMate);

	// A friend counts more.
	f.SetFriends(1, { 2 });
	CHECK(f.Get(1, 2) == SocialRelation::Friend);
	CHECK(f.Get(2, 1) == SocialRelation::GuildMate);

	f.SetGuild(0, { 1, 2 });
	CHECK(f.Get(2, 1) == SocialRelation::None);
	CHECK(f.Get(2, 3) == SocialRelation::None);
}

TEST_CASE("Friends and guild mates are visited once, and nobody visits itself", "[social]")
{
	using Relations = std::map<uint64, SocialRelation>;

	RelationFixture f;
	f.SetGuild(7, { 1, 2, 3 });
	f.SetFriends(1, { 1, 2, 9 });
	CHECK(f.GetAll(1) == Relations{ { 2, SocialRelation::Friend }, { 3, SocialRelation::GuildMate }, { 9, SocialRelation::Friend } });
	CHECK(f.GetAll(3) == Relations{ { 1, SocialRelation::GuildMate }, { 2, SocialRelation::GuildMate } });
	CHECK(f.GetAll(9).empty());
}

TEST_CASE("Who left the guild is not visited", "[social]")
{
	using Relations = std::map<uint64, SocialRelation>;

	RelationFixture f;
	f.SetGuild(7, { 1, 2, 3, 4 });
	f.SetGuild(0, { 2, 2 });
	f.SetGuild(8, { 3 });

	// Told twice, as after a reconnect.
	f.SetGuild(7, { 1, 4 });
	CHECK(f.GetAll(1) == Relations{ { 4, SocialRelation::GuildMate } });
	CHECK(f.GetAll(2).empty());
	CHECK(f.GetAll(3).empty());
}

TEST_CASE("A login in a guild of 1,000 visits every member once and nobody else", "[social]")
{
	RelationFixture f;
	std::vector<uint64> members(1000);
	std::iota(members.begin(), members.end(), 1);
	f.SetGuild(7, members);
	std::iota(members.begin(), members.end(), 5000);
	f.SetGuild(8, members);

	const auto all = f.GetAll(500);
	CHECK(all.size() == 999);
	CHECK(all.begin()->first == 1);
	CHECK(all.rbegin()->first == 1000);
	CHECK_FALSE(all.contains(500));
}
