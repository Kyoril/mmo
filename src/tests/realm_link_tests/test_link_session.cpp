// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_link/link_session.h"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	/// A connection that keeps what is sent until the test delivers it.
	struct TestConnection final : LinkConnection
	{
		Buffer sent;
		size_t flushed = 0;

		void setListener(Listener&) override {}
		void resetListener() override {}
		asio::ip::address getRemoteAddress() const override { return {}; }
		void startReceiving() override {}
		void resumeParsing() override {}
		void flush() override { flushed = sent.size(); }
		void close() override {}
		Buffer& getSendBuffer() override { return sent; }
		void SetMaxReceiveBufferSize(size_t) override {}
		void Post(const std::function<void()> work) override { work(); }
	};

	struct Side
	{
		explicit Side(const GameTime& clock, const LinkHoldTimes hold = {})
			: session([&clock]() { return clock; }, hold, [this](auth::IncomingPacket& content)
			{
				uint64 value = 0;
				ids.push_back(content.GetId());
				content >> io::read<uint64>(value);
				values.push_back(value);
				return PacketParseResult::Pass;
			})
		{
		}

		void Send(const uint8 id, const uint64 value, const bool flush = true)
		{
			session.SendPacket([id, value](auth::OutgoingPacket& packet)
			{
				packet.Start(id);
				packet << io::write<uint64>(value);
				packet.Finish();
			}, flush);
		}

		std::vector<uint8> ids;
		std::vector<uint64> values;
		LinkSession session;
		std::shared_ptr<TestConnection> connection;
	};

	/// Two sides that are connected.
	struct LinkedSides
	{
		GameTime now = 1000;
		Side a{ now };
		Side b{ now };

		LinkedSides() { Connect(); }

		void Connect()
		{
			a.connection = std::make_shared<TestConnection>();
			b.connection = std::make_shared<TestConnection>();
			REQUIRE(a.session.Attach(a.connection, b.session.GetLastReceived()));
			REQUIRE(b.session.Attach(b.connection, a.session.GetLastReceived()));
		}

		static void Deliver(const Side& from, Side& to)
		{
			const Buffer data = from.connection->sent.substr(0, from.connection->flushed);
			from.connection->sent.erase(0, from.connection->flushed);
			from.connection->flushed = 0;
			io::MemorySource source{ data.data(), data.data() + data.size() };
			while (!source.end())
			{
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == receive_state::Complete);
				REQUIRE(to.session.HandlePacket(packet) == PacketParseResult::Pass);
			}
		}
	};
}

TEST_CASE("A link whose other side closed it is held for five seconds", "[link_session]")
{
	LinkedSides link;
	link.a.session.Detach(LinkEnd::Closed);
	link.now += 4999;
	CHECK_FALSE(link.a.session.IsLost());
	link.now += 1;
	CHECK(link.a.session.IsLost());
}

TEST_CASE("A silent link is held for thirty seconds", "[link_session]")
{
	LinkedSides link;
	link.a.session.Detach(LinkEnd::Silent);
	link.now += 29999;
	CHECK_FALSE(link.a.session.IsLost());
	link.now += 1;
	CHECK(link.a.session.IsLost());
}

TEST_CASE("A packet keeps op code and body over a link", "[link_session]")
{
	LinkedSides link;
	link.a.Send(7, 0x1122334455667788);
	LinkedSides::Deliver(link.a, link.b);
	CHECK(link.b.ids == std::vector<uint8>{ 7 });
	CHECK(link.b.values == std::vector<uint64>{ 0x1122334455667788 });
}

TEST_CASE("Packets that are not flushed go out together", "[link_session]")
{
	LinkedSides link;
	link.a.Send(1, 1, false);
	link.a.Send(1, 2, false);
	LinkedSides::Deliver(link.a, link.b);
	CHECK(link.b.values.empty());

	link.a.session.Flush();
	LinkedSides::Deliver(link.a, link.b);
	CHECK(link.b.values == std::vector<uint64>{ 1, 2 });
}

TEST_CASE("Whoever says goodbye is lost at once", "[link_session]")
{
	LinkedSides link;
	link.a.Send(1, 5);
	link.a.session.SayGoodbye();
	CHECK_FALSE(link.b.session.HasLeft());
	LinkedSides::Deliver(link.a, link.b);
	CHECK(link.b.session.HasLeft());
	CHECK(link.b.session.IsLost());
	CHECK(link.b.values == std::vector<uint64>{ 5 });
}

TEST_CASE("Everything is confirmed only when the other side has it", "[link_session]")
{
	LinkedSides link;
	CHECK(link.a.session.IsConfirmed());
	link.a.Send(1, 5);
	CHECK_FALSE(link.a.session.IsConfirmed());

	LinkedSides::Deliver(link.a, link.b);
	link.now += LinkSession::ConfirmInterval;
	REQUIRE(link.b.session.Update());
	CHECK_FALSE(link.a.session.IsConfirmed());
	LinkedSides::Deliver(link.b, link.a);
	CHECK(link.a.session.IsConfirmed());
}

TEST_CASE("A packet that makes no sense does not stop the ones after it", "[link_session]")
{
	GameTime now = 1000;
	Side from{ now };
	std::vector<uint8> ids;
	LinkSession to{ [&now]() { return now; }, {}, [&ids](auth::IncomingPacket& content)
	{
		ids.push_back(content.GetId());
		return content.GetId() == 1 ? PacketParseResult::Disconnect : PacketParseResult::Pass;
	} };
	from.connection = std::make_shared<TestConnection>();
	REQUIRE(from.session.Attach(from.connection, 0));
	from.Send(1, 0);
	from.Send(2, 0);

	io::MemorySource source{ from.connection->sent.data(), from.connection->sent.data() + from.connection->sent.size() };
	for (int32 i = 0; i < 2; ++i)
	{
		auth::IncomingPacket packet;
		REQUIRE(auth::IncomingPacket::Start(packet, source) == receive_state::Complete);
		CHECK(to.HandlePacket(packet) == PacketParseResult::Pass);
	}
	CHECK(ids == std::vector<uint8>{ 1, 2 });
}
