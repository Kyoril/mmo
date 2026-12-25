// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "follow_links.h"

#include <utility>

namespace mmo
{
	std::optional<FollowLinks::Followed> FollowLinks::Follow(const uint64 follower, Followed target)
	{
		std::optional<Followed> previous = Stop(follower);
		if (previous && previous->character == target.character)
		{
			previous.reset();
		}

		m_followed.emplace(follower, std::move(target));
		return previous;
	}

	std::optional<FollowLinks::Followed> FollowLinks::Stop(const uint64 follower)
	{
		auto stopped = m_followed.extract(follower);
		return stopped ? std::optional(std::move(stopped.mapped())) : std::nullopt;
	}

	bool FollowLinks::IsFollowing(const uint64 follower, const uint64 target, const WorkerId worker) const
	{
		const Followed* const followed = GetFollowed(follower);
		return followed && followed->character == target && followed->worker == worker;
	}

	bool FollowLinks::SetPlace(const uint64 follower, const uint64 target, const WorkerId worker, const MapId map, const InstanceId& instance)
	{
		if (!IsFollowing(follower, target, worker))
		{
			return false;
		}

		Followed& followed = m_followed.at(follower);
		followed.map = map;
		followed.instance = instance;
		return true;
	}

	const FollowLinks::Followed* FollowLinks::GetFollowed(const uint64 follower) const
	{
		const auto it = m_followed.find(follower);
		return it != m_followed.end() ? &it->second : nullptr;
	}

	void FollowLinks::AddFollower(const uint64 target, const uint64 follower, const WorkerId worker)
	{
		m_followers[target][follower] = worker;
	}

	void FollowLinks::RemoveFollower(const uint64 target, const uint64 follower, const WorkerId worker)
	{
		const auto it = m_followers.find(target);
		if (it == m_followers.end())
		{
			return;
		}

		if (const auto link = it->second.find(follower); link != it->second.end() && link->second == worker)
		{
			it->second.erase(link);
			if (it->second.empty())
			{
				m_followers.erase(it);
			}
		}
	}

	FollowLinks::Followers FollowLinks::GetFollowers(const uint64 target) const
	{
		const auto it = m_followers.find(target);
		return it != m_followers.end() ? it->second : Followers();
	}

	FollowLinks::Followers FollowLinks::TakeFollowers(const uint64 target)
	{
		auto taken = m_followers.extract(target);
		return taken ? std::move(taken.mapped()) : Followers();
	}
}
