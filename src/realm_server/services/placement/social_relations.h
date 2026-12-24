// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "shard_directory.h"

#include <unordered_map>
#include <unordered_set>

namespace mmo
{
	/// What placement knows about who belongs together, as the friend and guild services told it.
	class SocialRelations final : public NonCopyable
	{
	public:
		explicit SocialRelations(MessageBus& bus);

	public:
		/// Gets what @p other is to @p character. A friend who is a guild mate too counts as a friend.
		[[nodiscard]] SocialRelation Get(uint64 character, uint64 other) const;

	private:
		/// Friends of the characters that are logging in or online.
		std::unordered_map<uint64, std::unordered_set<uint64>> m_friends;

		/// The guilds of all characters that are in one.
		std::unordered_map<uint64, uint64> m_guilds;
	};
}
