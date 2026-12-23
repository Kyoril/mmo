// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	namespace game
	{
		/// Which server a packet of the client is meant for.
		enum class PacketTarget : uint8
		{
			Realm,
			Node,

			/// Handled by the connection it arrives on and never passed on.
			Connection
		};

		/// What both servers and the client have to know about an opcode of the client.
		struct ClientOpcodeInfo
		{
			/// Name of the enumerator in client_realm_packet.
			const char* name;

			PacketTarget target;

			/// Lowest GM level (gm_level) an account needs to send it.
			uint8 minGmLevel;
		};

		/// Looks up an opcode of client_realm_packet.
		/// @returns nullptr if there is no such opcode.
		const ClientOpcodeInfo* GetClientOpcodeInfo(uint16 opCode);

		/// Whether the opcode is handled by the world node the character is on.
		bool IsNodeOpcode(uint16 opCode);

		/// Whether a world node accepts the opcode from a client whose account has the GM level.
		bool IsAllowedOnNode(uint16 opCode, uint8 gmLevel);
	}
}
