// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_connection.h"
#include "game_protocol.h"

#include "log/default_log_levels.h"

namespace mmo
{
	namespace game
	{
		/// Writes a Ping, PingNode or Pong, which look the same.
		inline void WritePing(OutgoingPacket& packet, const uint16 opCode, const uint32 sequence)
		{
			packet.Start(opCode);
			packet << io::write<uint32>(sequence);
			packet.Finish();
		}

		/// Answers the Ping of a client at once, on the connection it came from.
		inline PacketParseResult AnswerPing(Connection& connection, IncomingPacket& packet)
		{
			uint32 sequence = 0;
			if (!(packet >> io::read<uint32>(sequence)))
			{
				WLOG("Failed to read Ping packet");
				return PacketParseResult::Disconnect;
			}

			connection.sendSinglePacket([sequence](OutgoingPacket& answer)
			{
				WritePing(answer, realm_client_packet::Pong, sequence);
			});
			return PacketParseResult::Pass;
		}
	}
}
