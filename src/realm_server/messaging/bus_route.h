// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "endpoint.h"
#include "message_ids.h"

#include <optional>
#include <vector>

namespace mmo
{
	/// What a message between processes is.
	enum class MessageKind : uint8
	{
		Order,
		Request,
		Answer,

		/// The request will not be answered.
		NoAnswer,

		Event,

		/// The sender wants the events with this id from now on. Has to stay the last one.
		Subscription
	};

	/// A message on its way to another process.
	struct RemoteMessage
	{
		/// How long the content may be.
		static constexpr uint32 MaxPayloadSize = 8 * 1024 * 1024;

		MessageKind kind = MessageKind::Order;
		Endpoint sender = Endpoint::Rest();
		Endpoint receiver = Endpoint::Rest();

		/// The type of the message. For an answer that of the request.
		MessageId id = {};

		/// The number of the request at the one who asks, 0 for anything else.
		uint64 request = 0;

		/// The message, written to a packet.
		std::vector<char> payload;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(kind);
			sender.Write(writer);
			receiver.Write(writer);
			writer << io::write<uint16>(id) << io::write<uint64>(request) << io::write<uint32>(payload.size());
			// In one piece: the ranges of the library go byte by byte.
			writer.Sink().Write(payload.data(), payload.size());
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 readKind = 0;
			if (!(reader >> io::read<uint8>(readKind)) || readKind > static_cast<uint8>(MessageKind::Subscription))
			{
				return false;
			}

			const std::optional<Endpoint> readSender = Endpoint::Read(reader);
			const std::optional<Endpoint> readReceiver = Endpoint::Read(reader);
			uint16 readId = 0;
			uint32 size = 0;
			if (!readSender || !readReceiver || !(reader >> io::read<uint16>(readId) >> io::read<uint64>(request) >> io::read<uint32>(size)) ||
				size > MaxPayloadSize)
			{
				return false;
			}

			payload.resize(size);
			if (reader.getSource()->read(payload.data(), size) != size)
			{
				return false;
			}

			kind = static_cast<MessageKind>(readKind);
			sender = *readSender;
			receiver = *readReceiver;
			id = static_cast<MessageId>(readId);
			return true;
		}
	};

	/// The way to another process.
	class IBusRoute
	{
	public:
		virtual ~IBusRoute() = default;

		/// Sends a message. Messages arrive in the order they were sent.
		virtual void Send(const RemoteMessage& message) = 0;

		/// Whether the other process is connected now. If not, what is sent arrives later or never.
		[[nodiscard]] virtual bool IsConnected() const = 0;
	};
}
