// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/services/friends/friend_messages.h"
#include "realm_server/services/guilds/guild_messages.h"
#include "realm_server/services/placement/social_relations.h"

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
	};
}

TEST_CASE("Strangers have no relation", "[social]")
{
	RelationFixture f;
	CHECK(f.relations.Get(1, 2) == SocialRelation::None);
	f.SetGuild(7, { 1 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::None);
	CHECK(f.relations.Get(2, 1) == SocialRelation::None);
	f.SetGuild(8, { 2 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::None);
}

TEST_CASE("Friendship counts for who has the friend on the list", "[social]")
{
	RelationFixture f;
	f.SetFriends(1, { 2, 3 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::Friend);
	CHECK(f.relations.Get(1, 3) == SocialRelation::Friend);
	CHECK(f.relations.Get(2, 1) == SocialRelation::None);

	f.SetFriends(1, { 3 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::None);
	f.SetFriends(1, {});
	CHECK(f.relations.Get(1, 3) == SocialRelation::None);
}

TEST_CASE("Members of one guild are guild mates", "[social]")
{
	RelationFixture f;
	f.SetGuild(7, { 1, 2, 3 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::GuildMate);
	CHECK(f.relations.Get(2, 1) == SocialRelation::GuildMate);

	// A friend counts more.
	f.SetFriends(1, { 2 });
	CHECK(f.relations.Get(1, 2) == SocialRelation::Friend);
	CHECK(f.relations.Get(2, 1) == SocialRelation::GuildMate);

	f.SetGuild(0, { 1, 2 });
	CHECK(f.relations.Get(2, 1) == SocialRelation::None);
	CHECK(f.relations.Get(2, 3) == SocialRelation::None);
}
