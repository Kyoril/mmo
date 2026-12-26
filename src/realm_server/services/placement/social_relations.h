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
		/// Visits everybody the character has a relation to, each once, online or not. A friend who is a guild mate too counts as a friend.
		void ForEach(uint64 character, const RelationVisitor& visit) const;

	private:
		void SetGuild(uint64 character, uint64 guild);

	private:
		/// Friends of the characters that are logging in or online.
		std::unordered_map<uint64, std::unordered_set<uint64>> m_friends;

		/// The guilds of all characters that are in one.
		std::unordered_map<uint64, uint64> m_guilds;

		/// The members of each guild.
		std::unordered_map<uint64, std::unordered_set<uint64>> m_members;
	};
}
