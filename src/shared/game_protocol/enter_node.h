// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace io
{
	class Reader;
	class Writer;
}

namespace mmo
{
	namespace game
	{
		/// Payload of realm_client_packet::EnterNode: how the client reaches the world node its
		/// character is on.
		struct EnterNodeData
		{
			/// Whether the client connects to the node itself. Otherwise the realm forwards everything
			/// and the remaining values are not sent.
			bool isDirect { false };

			/// Address (ip or dns name) and port the node listens on for players.
			String address;
			uint16 port { 0 };

			/// One-time ticket and the character it is for, see DeriveTicketKey.
			uint64 ticketId { 0 };
			uint64 characterId { 0 };
		};

		io::Writer& operator<<(io::Writer& writer, const EnterNodeData& data);
		io::Reader& operator>>(io::Reader& reader, EnterNodeData& data);
	}
}
