// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/database.h"

#include <deque>

namespace mmo
{
	/// Keeps what the hub stores, across the processes of a test.
	struct MemoryHubDatabase : IHubDatabase
	{
		HubStateData state;
		bool isBroken = false;

		std::optional<HubStateData> StartHub() override
		{
			if (isBroken)
			{
				return std::nullopt;
			}
			++state.starts;
			return state;
		}

		void AddHubMember(const HubMember& member) override
		{
			(member.kind == LinkKind::Worker ? state.nextWorker : state.nextNode) = member.number + 1;
			std::erase_if(state.members, [&member](const HubMember& other) { return other.kind == member.kind && other.name == member.name; });
			state.members.push_back(member);
		}

		void RemoveHubMember(const LinkKind kind, const uint64 number) override
		{
			std::erase_if(state.members, [kind, number](const HubMember& other) { return other.kind == kind && other.number == number; });
		}

		void ForgetHub() override
		{
			state.members.clear();
			state.switches.clear();
			state.shutdownAt = 0;
			state.timeOffset = 0;
			state.isTimeChanged = false;
		}

		void SetRealmShutdown(const uint64 at) override { state.shutdownAt = at; }

		void SetRealmTime(const uint64 offset, const bool isChanged) override
		{
			state.timeOffset = offset;
			state.isTimeChanged = isChanged;
		}

		void SetSubsystemSwitch(const uint8 subsystem, const bool isEnabled) override
		{
			std::erase_if(state.switches, [subsystem](const auto& other) { return other.first == subsystem; });
			state.switches.emplace_back(subsystem, isEnabled);
		}
	};

	struct MemoryHubDatabaseFixture
	{
		MemoryHubDatabase database;
		std::deque<std::function<void()>> databaseWork;
		AsyncHubDatabase hubDatabase{
			[this](uint64, std::function<void(IHubDatabase&)> work) { databaseWork.push_back([this, work = std::move(work)]() { work(database); }); },
			[this](std::function<void()> result) { databaseWork.push_back(std::move(result)); } };

		void RunDatabase()
		{
			while (!databaseWork.empty())
			{
				const std::function<void()> work = std::move(databaseWork.front());
				databaseWork.pop_front();
				work();
			}
		}
	};
}
