// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "catch.hpp"
#include "message_bus_fixture.h"

#include "realm_server/messaging/bus_route.h"

#include <memory>
#include <vector>

namespace mmo
{
	/// One way of a link between two buses. Holds the messages until the test delivers them.
	struct TestRoute final : IBusRoute
	{
		std::deque<std::vector<char>> packets;
		bool isConnected = true;

		[[nodiscard]] bool IsConnected() const override { return isConnected; }

		void Send(const RemoteMessage& message) override
		{
			std::vector<char> packet;
			io::VectorSink sink{ packet };
			io::Writer writer{ sink };
			message.Write(writer);
			packets.push_back(std::move(packet));
		}

		/// Hands everything that is waiting to the bus at the other end.
		void DeliverTo(MessageBus& bus)
		{
			while (!packets.empty())
			{
				const std::vector<char> packet = std::move(packets.front());
				packets.pop_front();
				io::MemorySource source{ packet.data(), packet.data() + packet.size() };
				io::Reader reader{ source };
				RemoteMessage message;
				REQUIRE(message.Read(reader));
				REQUIRE(source.getRest() == 0);
				bus.Receive(message);
			}
		}
	};

	/// A hub and two workers, each with a bus of its own. In front of every bus the messages of one process
	/// stay in their order; the test decides which process comes first.
	struct LinkedBusFixture
	{
		static constexpr WorkerId First = 1;
		static constexpr WorkerId Second = 2;

		MessageBusFixture hub;
		MessageBusFixture first;
		MessageBusFixture second;

		TestRoute hubToFirst;
		TestRoute hubToSecond;
		TestRoute firstToHub;
		TestRoute secondToHub;
		TestRoute firstToSecond;
		TestRoute secondToFirst;

		LinkedBusFixture()
		{
			hub.bus.SetHub();
			hub.bus.AddWorkerRoute(First, hubToFirst);
			hub.bus.AddWorkerRoute(Second, hubToSecond);
			first.bus.SetWorker(First);
			first.bus.SetHubRoute(firstToHub);
			first.bus.SetServicesOpen(true);
			first.bus.AddWorkerRoute(Second, firstToSecond);
			second.bus.SetWorker(Second);
			second.bus.SetHubRoute(secondToHub);
			second.bus.SetServicesOpen(true);
			second.bus.AddWorkerRoute(First, secondToFirst);
		}

		/// Runs everything in all three processes until nothing is left.
		void DeliverAll()
		{
			const auto hasWork = [this]()
			{
				return !hub.queue.empty() || !first.queue.empty() || !second.queue.empty() || !hubToFirst.packets.empty() || !hubToSecond.packets.empty() ||
					!firstToHub.packets.empty() || !secondToHub.packets.empty() || !firstToSecond.packets.empty() || !secondToFirst.packets.empty();
			};
			while (hasWork())
			{
				firstToHub.DeliverTo(hub.bus);
				secondToHub.DeliverTo(hub.bus);
				hub.Deliver();
				hubToFirst.DeliverTo(first.bus);
				secondToFirst.DeliverTo(first.bus);
				first.Deliver();
				hubToSecond.DeliverTo(second.bus);
				firstToSecond.DeliverTo(second.bus);
				second.Deliver();
			}
		}
	};
}
