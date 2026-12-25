// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "catch.hpp"

#include "auth_protocol/auth_connection.h"
#include "binary_io/string_sink.h"
#include "binary_io/writer.h"
#include "login_server/database.h"

#include <functional>
#include <string>
#include <vector>

namespace mmo
{
	/// A connection that records what a session does to it instead of touching a socket.
	///
	/// Nothing here runs work on its own: `Post` collects rather than dispatches, so a test
	/// can ask the question that matters -- did this reach the connection directly, or did it
	/// come through the strand? -- without threads or timing.
	class RecordingConnection final : public AbstractConnection<auth::Protocol>
	{
	public:
		Listener* listener = nullptr;

		/// The buffer a session writes its packets into, exactly as the real connection's is.
		Buffer sendBuffer;

		/// One entry per flush: the bytes that would have gone on the wire.
		std::vector<std::string> flushed;

		/// Work handed to the strand and not yet run, in the order it was posted.
		std::vector<std::function<void()>> postedToStrand;

		void setListener(Listener& listener_) override { listener = &listener_; }
		void resetListener() override { listener = nullptr; }
		asio::ip::address getRemoteAddress() const override { return asio::ip::address_v4::loopback(); }
		void startReceiving() override {}
		void resumeParsing() override {}
		void close() override {}
		Buffer& getSendBuffer() override { return sendBuffer; }
		void SetMaxReceiveBufferSize(std::size_t) override {}

		void flush() override
		{
			if (sendBuffer.empty())
			{
				return;
			}

			flushed.push_back(sendBuffer);
			sendBuffer.clear();
		}

		void Post(std::function<void()> work) override
		{
			postedToStrand.push_back(std::move(work));
		}

		/// Runs everything currently queued on the strand, in order.
		///
		/// Swapped out first because the work may post more -- a kick posted from inside a
		/// completion, for one -- and appending to the vector being iterated is undefined.
		void RunStrand()
		{
			std::vector<std::function<void()>> work;
			work.swap(postedToStrand);

			for (const auto& item : work)
			{
				item();
			}
		}

		/// Whether anything at all has been written towards the wire.
		[[nodiscard]] bool WroteAnything() const { return !sendBuffer.empty() || !flushed.empty(); }
	};

	/// An AsyncDatabase that holds the request instead of running it.
	///
	/// Production hands the request to a pool thread and the result back through a dispatcher.
	/// Holding the request lets a test decide when that pool thread returns; running the result
	/// inline on the caller models the essential property of the real dispatcher -- the
	/// completion runs on a thread that is not this session's strand.
	struct HeldDatabase
	{
		std::function<void(IDatabase&)> pendingWork;

		AsyncDatabase async{
			[this](uint64, std::function<void(IDatabase&)> work) { pendingWork = std::move(work); },
			[](std::function<void()> action) { action(); } };

		/// Completes the outstanding request, as the database pool thread would.
		void Complete(IDatabase& database)
		{
			REQUIRE(pendingWork);

			auto work = std::move(pendingWork);
			pendingWork = nullptr;
			work(database);
		}
	};

	/// Wraps a body in the auth protocol's framing, ready to be parsed as an incoming packet.
	inline std::string framePacket(const uint8 opCode, const std::string& body)
	{
		std::string framed;
		io::StringSink sink{ framed };
		auth::OutgoingPacket out{ sink };
		out.Start(opCode);
		out << io::write_range(body.begin(), body.end());
		out.Finish();

		return framed;
	}
}
