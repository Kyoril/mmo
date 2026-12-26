// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "catch.hpp"
#include "memory_dungeon_database.h"
#include "message_bus_fixture.h"
#include "recording_shard_link.h"

#include "realm_server/services/groups/group_messages.h"
#include "realm_server/services/placement/placement_service.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace mmo
{
	inline namespace placement_test
	{
		constexpr MapId Alestia = 0;
		constexpr MapId Crypt = 1;
		constexpr MapId Tower = 2;
		constexpr NodeId NodeA = 1;
		constexpr NodeId NodeB = 2;
		constexpr WorkerId First = 1;
		constexpr WorkerId Second = 2;
		constexpr uint64 Party = 7;

		/// Placement with two workers. Characters below 1000 are the tests', the session of a character is a number of its own.
		struct PlacementServiceFixture : MessageBusFixture, MemoryDungeonDatabaseFixture
		{
			static constexpr Endpoint Self = Endpoint::Service(ServiceId::Placement);

			template<class T>
			using Received = std::vector<std::pair<WorkerId, T>>;

			RecordingShardLink link;
			std::unique_ptr<PlacementService> service;
			std::map<uint64, CharacterPlaced> answers;
			Received<QueueMoved> queueMoved;

			explicit PlacementServiceFixture(const ShardLimits& limits = {})
			{
				service = std::make_unique<PlacementService>(bus, dungeonDatabase, limits, link, [](const MapId map) { return map != Alestia; }, [this]() { return now; });
				service->GetShards().OnNodeChanged(NodeA, { Alestia, Crypt, Tower }, 1000);
				Record(queueMoved);
			}

			static ShardLimits Limits(const uint32 maxShards, const uint32 softLimit, const uint32 hardLimit)
			{
				ShardLimits limits;
				limits.maxShardsPerMap = maxShards;
				limits.softLimit = softLimit;
				limits.hardLimit = hardLimit;
				return limits;
			}

			template<class T>
			void Record(Received<T>& received)
			{
				for (const WorkerId worker : { First, Second })
				{
					bus.Handle<T>(Endpoint::Worker(worker), [&received, worker](Endpoint, const T& message) { received.emplace_back(worker, message); });
				}
			}

			template<class T>
			void Tell(T message, const WorkerId worker = First)
			{
				bus.Send(Endpoint::Worker(worker), Self, std::move(message));
				Deliver();
			}

			/// Asks for a place. The answer is in answers, under the session.
			void Ask(const PlaceCharacter& request, const WorkerId worker = First)
			{
				answers.erase(request.session);
				bus.Request<PlaceCharacter>(Endpoint::Worker(worker), Self, request, [this, session = request.session](const std::optional<CharacterPlaced>& answer)
				{
					if (answer)
					{
						answers[session] = *answer;
					}
				}, PlacementLimit);
				Deliver();
			}

			static PlaceCharacter Login(const uint64 character, const uint64 session, const MapId map = Alestia)
			{
				PlaceCharacter request;
				request.character = character;
				request.session = session;
				request.map = map;
				request.isLogin = 1;
				return request;
			}

			static PlaceCharacter Change(const uint64 character, const uint64 session, const MapId map)
			{
				PlaceCharacter request = Login(character, session, map);
				request.isLogin = 0;
				return request;
			}

			/// The nodes confirm all shards that were ordered.
			void OpenShards()
			{
				for (size_t i = 0; i < link.requested.size(); ++i)
				{
					service->GetShards().OnShardOpened(link.requested[i].id);
				}
				Deliver();
			}

			/// A character gets a place and arrives. The node reports a new dungeon instance before that.
			/// @returns The instance it is in.
			InstanceId Enter(const PlaceCharacter& request, const WorkerId worker = First)
			{
				Ask(request, worker);
				OpenShards();
				REQUIRE(answers.contains(request.session));
				REQUIRE(answers[request.session].result == PlacementResult::Placed);
				service->GetShards().OnShardOpened(answers[request.session].instance);
				Tell(CharacterArrived{ request.character, request.session }, worker);
				return answers[request.session].instance;
			}

			void ChangeGroup(const uint64 leader, const std::vector<uint64>& members, const uint64 group = Party)
			{
				bus.Publish(Endpoint::Service(ServiceId::Groups), GroupChanged{ group, leader, members });
				Deliver();
			}

			void Wait(const GameTime time)
			{
				for (const GameTime end = now + time; now < end;)
				{
					now += constants::OneSecond;
					bus.Update();
					service->Update();
					Deliver();
				}
			}

			const ShardDirectory& Directory() const { return service->GetShards().GetDirectory(); }
		};

		/// Strangers get a shard of their own, up to two of a map. Friends and groups still fit.
		struct TwoShardsFixture : PlacementServiceFixture
		{
			TwoShardsFixture() : PlacementServiceFixture(Limits(2, 1, 10)) {}
		};

		/// A map has places for two characters.
		struct FullWorldFixture : PlacementServiceFixture
		{
			FullWorldFixture() : PlacementServiceFixture(Limits(2, 1, 1)) {}
		};
	}
}
