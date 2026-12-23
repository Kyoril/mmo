// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "mmo_client/systems/party_member.h"

using namespace mmo;

namespace
{
	PartyMember MemberOnMap(const uint32 mapId)
	{
		PartyMember member;
		member.status = group_member_status::Online;
		member.mapId = mapId;
		member.hasPosition = true;
		return member;
	}
}

TEST_CASE("A party member is shown on the map it is on", "[party_member]")
{
	CHECK(MemberOnMap(1).IsOnMap(1));
	CHECK_FALSE(MemberOnMap(1).IsOnMap(0));
}

TEST_CASE("A party member in another shard looks like one on another map", "[party_member]")
{
	PartyMember member = MemberOnMap(1);
	member.status |= group_member_status::OtherShard;
	CHECK_FALSE(member.IsOnMap(1));
}

TEST_CASE("A party member without a reported position is on no map", "[party_member]")
{
	PartyMember member = MemberOnMap(0);
	member.hasPosition = false;
	CHECK_FALSE(member.IsOnMap(0));
}
