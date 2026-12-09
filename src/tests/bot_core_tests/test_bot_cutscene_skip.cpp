// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The headless bot skips cutscenes on its own, but only once the realm forwards its packets to the
// world node: the intro of a new character is announced before that.

#include "catch.hpp"

#include "bot_core/bot_realm_connector.h"
#include "shared/game_protocol/game_outgoing_packet.h"

#include "binary_io/string_sink.h"
#include "binary_io/memory_source.h"

#include <memory>
#include <string>

using namespace mmo;

namespace
{
	/// Hands the connector a packet as if the realm had sent it.
	template<class F>
	void Receive(BotRealmConnector& connector, F generator)
	{
		std::string buffer;
		io::StringSink sink(buffer);
		game::OutgoingPacket outPacket(sink);
		generator(outPacket);

		io::MemorySource source(buffer);
		game::IncomingPacket packet;
		REQUIRE(game::IncomingPacket::Start(packet, source) == receive_state::Complete);
		connector.HandleIncomingPacket(packet);
	}

	void ReceiveCutsceneStart(BotRealmConnector& connector)
	{
		Receive(connector, [](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::CutsceneStart);
				packet << io::write<uint32>(1);
				packet.Finish();
			});
	}

	void ReceiveLoginVerifyWorld(BotRealmConnector& connector)
	{
		Receive(connector, [](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::LoginVerifyWorld);
				packet << io::write<uint32>(0)
					<< io::write<float>(0.0f) << io::write<float>(0.0f) << io::write<float>(0.0f)
					<< io::write<float>(0.0f);
				packet.Finish();
			});
	}
}

TEST_CASE("A bot skips an intro cutscene only after the world entry is verified", "[bot_cutscene]")
{
	// The io service never runs: the first packet sent stays "in flight" and every further one
	// collects in the send buffer, so a Begin + End pair is visible there.
	asio::io_service io;
	const auto connector = std::make_shared<BotRealmConnector>(io);
	// Registers the handlers a fresh connection has, the cutscene ones among them
	REQUIRE(connector->connectionEstablished(true));
	connector->PrimeWorldSessionForTesting(1);

	ReceiveCutsceneStart(*connector);

	// Anything sent now would be dropped by the realm
	CHECK(connector->getSendBuffer().empty());

	ReceiveLoginVerifyWorld(*connector);
	CHECK_FALSE(connector->getSendBuffer().empty());
}

TEST_CASE("A bot in the world skips a cutscene at once", "[bot_cutscene]")
{
	asio::io_service io;
	const auto connector = std::make_shared<BotRealmConnector>(io);
	// Registers the handlers a fresh connection has, the cutscene ones among them
	REQUIRE(connector->connectionEstablished(true));
	connector->PrimeWorldSessionForTesting(1);

	ReceiveLoginVerifyWorld(*connector);
	ReceiveCutsceneStart(*connector);

	CHECK_FALSE(connector->getSendBuffer().empty());
}
