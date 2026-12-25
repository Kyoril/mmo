// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "game/game.h"
#include "messaging/endpoint.h"

#include <map>
#include <optional>
#include <unordered_map>

namespace mmo
{
	/// Which game masters of this worker follow somebody, and who follows the characters of this worker. The two ends of a
	/// link can be on different workers.
	class FollowLinks final : public NonCopyable
	{
	public:
		/// Somebody who is followed.
		struct Followed
		{
			uint64 character = 0;
			WorkerId worker = 0;
			String name;

			/// Where the character arrived last. The instance is nil if that is not known.
			MapId map = 0;
			InstanceId instance;
		};

		/// The followers of a character and their workers.
		using Followers = std::map<uint64, WorkerId>;

	public:
		/// A character of this worker follows somebody, instead of anybody else.
		/// @returns Whom it followed before, unless that is the same one.
		std::optional<Followed> Follow(uint64 follower, Followed target);

		/// A character of this worker follows nobody any more.
		/// @returns Whom it followed.
		std::optional<Followed> Stop(uint64 follower);

		/// Whether a character of this worker follows this one, who plays on this worker. News from another worker are
		/// late: the target has left it.
		[[nodiscard]] bool IsFollowing(uint64 follower, uint64 target, WorkerId worker) const;

		/// Somebody who is followed arrived somewhere.
		/// @param worker The worker that says so.
		/// @returns false if the character does not follow this one there (any more).
		bool SetPlace(uint64 follower, uint64 target, WorkerId worker, MapId map, const InstanceId& instance);

		/// Gets whom a character of this worker follows, or nullptr.
		[[nodiscard]] const Followed* GetFollowed(uint64 follower) const;

		/// Somebody follows a character of this worker.
		void AddFollower(uint64 target, uint64 follower, WorkerId worker);

		/// Somebody no longer follows a character of this worker.
		/// @param worker The worker that says so. Late if the follower plays elsewhere now, and ignored then.
		void RemoveFollower(uint64 target, uint64 follower, WorkerId worker);

		[[nodiscard]] Followers GetFollowers(uint64 target) const;

		/// Gets the followers of a character that leaves, and forgets them.
		Followers TakeFollowers(uint64 target);

	private:
		std::unordered_map<uint64, Followed> m_followed;

		/// By target.
		std::unordered_map<uint64, Followers> m_followers;
	};
}
