// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_link/message_channel.h"

#include <optional>
#include <vector>

using namespace mmo;

namespace
{
	std::vector<char> MakePayload(const char content)
	{
		return { content };
	}

	/// Sends everything that is held to the other side, which takes what it does not have yet.
	void Repeat(const MessageChannel& from, MessageChannel& to, std::vector<char>& delivered)
	{
		from.ForEachHeld([&to, &delivered](const uint64 number, const std::vector<char>& payload)
		{
			const std::optional<bool> isNew = to.Receive(number);
			REQUIRE(isNew.has_value());
			if (*isNew)
			{
				delivered.push_back(payload.front());
			}
		});
	}

	std::vector<uint64> GetHeld(const MessageChannel& channel)
	{
		std::vector<uint64> numbers;
		channel.ForEachHeld([&numbers](const uint64 number, const std::vector<char>&) { numbers.push_back(number); });
		return numbers;
	}
}

TEST_CASE("Messages are numbered from one and held until they are confirmed", "[message_channel]")
{
	MessageChannel channel;
	CHECK(channel.Add(MakePayload('a')) == 1);
	CHECK(channel.Add(MakePayload('b')) == 2);
	CHECK(channel.Add(MakePayload('c')) == 3);

	CHECK(channel.Confirm(2));
	CHECK(GetHeld(channel) == std::vector<uint64>{ 3 });

	// Late news of an older confirmation.
	CHECK(channel.Confirm(1));
	CHECK(GetHeld(channel) == std::vector<uint64>{ 3 });

	CHECK_FALSE(channel.Confirm(4));
	CHECK(GetHeld(channel) == std::vector<uint64>{ 3 });

	CHECK(channel.Confirm(3));
	CHECK(GetHeld(channel).empty());
	CHECK(channel.Add(MakePayload('d')) == 4);
}

TEST_CASE("A message that arrives twice is recognized, and a gap as well", "[message_channel]")
{
	MessageChannel channel;
	CHECK(channel.GetLastReceived() == 0);
	CHECK(channel.Receive(1) == true);
	CHECK(channel.Receive(2) == true);
	CHECK(channel.Receive(2) == false);
	CHECK(channel.Receive(1) == false);
	CHECK(channel.Receive(4) == std::nullopt);
	CHECK(channel.GetLastReceived() == 2);
	CHECK(channel.Receive(3) == true);
	CHECK(channel.Receive(0) == false);
}

TEST_CASE("Wherever the connection breaks, every message is delivered once and in order", "[message_channel]")
{
	enum class Cut { BeforeDelivery, AfterDelivery, AfterConfirmation };
	const std::vector<char> all{ '0', '1', '2', '3', '4', '5', '6', '7', '8', '9' };

	for (size_t position = 0; position < all.size(); ++position)
	{
		for (const Cut cut : { Cut::BeforeDelivery, Cut::AfterDelivery, Cut::AfterConfirmation })
		{
			CAPTURE(position, static_cast<int>(cut));
			MessageChannel sender;
			MessageChannel receiver;
			std::vector<char> delivered;
			bool isConnected = true;

			for (size_t i = 0; i < all.size(); ++i)
			{
				const uint64 number = sender.Add(MakePayload(all[i]));
				if (i == position && cut == Cut::BeforeDelivery)
				{
					isConnected = false;
				}
				if (!isConnected)
				{
					continue;
				}

				REQUIRE(receiver.Receive(number) == true);
				delivered.push_back(all[i]);
				if (i == position && cut == Cut::AfterDelivery)
				{
					isConnected = false;
					continue;
				}

				REQUIRE(sender.Confirm(receiver.GetLastReceived()));
				isConnected = !(i == position && cut == Cut::AfterConfirmation);
			}

			// Connected again: both say what they have, the rest is repeated.
			REQUIRE(sender.Confirm(receiver.GetLastReceived()));
			Repeat(sender, receiver, delivered);
			CHECK(delivered == all);
		}
	}
}

TEST_CASE("The other side is lost when it was away for as long as allowed", "[message_channel]")
{
	MessageChannel channel;
	CHECK_FALSE(channel.IsLost(1000000));

	channel.OnDisconnected(1000, 30000);
	CHECK_FALSE(channel.IsLost(1000 + 29999));
	CHECK(channel.IsLost(1000 + 30000));

	// Losing the next attempt as well does not start the time again.
	channel.OnDisconnected(20000, 5000);
	CHECK_FALSE(channel.IsLost(1000 + 29999));
	CHECK(channel.IsLost(1000 + 30000));

	channel.OnConnected();
	CHECK_FALSE(channel.IsLost(1000000));
}

TEST_CASE("The other side is lost when too much waits for it", "[message_channel]")
{
	MessageChannel channel;
	channel.Add(std::vector<char>(MessageChannel::MaxHeldBytes - 1));
	CHECK_FALSE(channel.IsLost(0));
	channel.Add(MakePayload('a'));
	CHECK_FALSE(channel.IsLost(0));
	channel.Add(MakePayload('b'));
	CHECK(channel.IsLost(0));

	// Confirmed messages no longer count.
	REQUIRE(channel.Confirm(1));
	CHECK_FALSE(channel.IsLost(0));
}
