// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "catch.hpp"

#include "recording_shard_link.h"

#include <algorithm>
#include <map>
#include <memory>

namespace mmo
{
	inline namespace closing_test
	{
		constexpr MapId Alestia = 0;
		constexpr MapId Crypt = 1;
		constexpr NodeId NodeA = 1;
		constexpr NodeId NodeB = 2;
		constexpr GameTime Second = constants::OneSecond;
		constexpr GameTime Minute = constants::OneMinute;

		using Kind = ClosingNotice::Kind;

		/// Two shards of one map: the first one on node A, the second one on node B.
		struct ClosingFixture
		{
			GameTime now = 1000 * Minute;
			RecordingShardLink link;
			std::unique_ptr<ShardService> service;
			std::vector<std::pair<uint64, ClosingNotice>> notices;
			std::vector<uint64> ready;
			std::map<uint64, LoginResult> logins;

			/// The friends of a character, nobody by default.
			std::map<uint64, std::vector<uint64>> friends;
			InstanceId a;
			InstanceId b;
			InstanceId c;

			explicit ClosingFixture(const uint32 softLimit = 10, const uint32 maxShards = 2, const bool autoMerge = false)
			{
				ShardLimits limits;
				limits.maxShardsPerMap = maxShards;
				limits.softLimit = softLimit;
				limits.hardLimit = softLimit * 2;
				limits.autoMerge = autoMerge;
				service = std::make_unique<ShardService>(limits, link, link, [this](const uint64 guid, const RelationVisitor& visit)
				{
					if (const auto it = friends.find(guid); it != friends.end())
					{
						for (const uint64 other : it->second)
						{
							visit(other, SocialRelation::Friend);
						}
					}
				}, [this]() { return now; });
				service->closingNotice.connect([this](const uint64 guid, const ClosingNotice& notice) { notices.emplace_back(guid, notice); });
				service->queuePlaceReady.connect([this](const uint64 guid) { ready.push_back(guid); });
				service->OnNodeChanged(NodeA, { Alestia, Crypt }, 1000);
				service->OnNodeChanged(NodeB, { Alestia, Crypt }, 1000);
			}

			/// Opens shards by filling them up one after the other. Nobody is left inside.
			void OpenShards(const uint32 count)
			{
				uint64 guid = 1000;
				while (link.requested.size() < count)
				{
					REQUIRE(guid < 1500);
					Login(++guid);
					service->OnShardOpened(link.requested.back().id);
				}
				a = link.requested[0].id;
				b = link.requested[1].id;
				c = count > 2 ? link.requested[2].id : InstanceId{};
				REQUIRE(link.requested[0].node != link.requested[1].node);
				for (; guid > 1000; --guid)
				{
					service->OnLeft(guid, false);
				}
			}

			void OpenTwoShards() { OpenShards(2); }

			static PlacementRequest Request(const uint64 guid)
			{
				PlacementRequest request;
				request.characterGuid = guid;
				request.mapId = Alestia;
				return request;
			}

			void Login(const uint64 guid, const uint64 leader = 0, std::vector<uint64> members = {})
			{
				PlacementRequest request = Request(guid);
				request.groupLeader = leader;
				request.groupMembers = std::move(members);
				logins.erase(guid);
				service->PlaceAtLogin(request, [this, guid](const LoginResult& result) { logins.insert_or_assign(guid, result); });
			}

			InstanceId LoginShard(const uint64 guid) const
			{
				const auto* placement = std::get_if<Placement>(&logins.at(guid));
				return placement ? placement->shard : InstanceId{};
			}

			void Put(const std::vector<uint64>& guids, const InstanceId& shard)
			{
				for (const uint64 guid : guids)
				{
					REQUIRE(service->PlaceInto(guid, shard, LocaleIndex::enUS));
					service->OnEntered(guid);
				}
			}

			InstanceId Place(const uint64 guid) const { return service->GetDirectory().GetShardOf(guid); }
			InstanceId Held(const uint64 guid) const { return service->GetDirectory().GetReservation(guid); }

			/// Lets the time pass in steps of a second.
			void Wait(const GameTime time)
			{
				for (const GameTime end = now + time; now < end;)
				{
					now += Second;
					service->Update();
				}
			}

			/// The node carries the move of a character out.
			void Arrive(const uint64 guid)
			{
				const InstanceId target = Held(guid);
				REQUIRE(service->PlaceInto(guid, target, LocaleIndex::enUS));
				service->OnEntered(guid);
			}

			uint32 Count(const uint64 guid, const Kind kind) const
			{
				return static_cast<uint32>(std::count_if(notices.begin(), notices.end(), [=](const auto& entry) { return entry.first == guid && entry.second.kind == kind; }));
			}
		};
	}
}
