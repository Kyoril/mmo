// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/endpoint.h"
#include "messaging/message_ids.h"
#include "messaging/message_lists.h"

#include "base/clock.h"
#include "base/sha1.h"

#include <vector>

namespace mmo
{
	/// How long a worker waits for the login server to verify a client.
	constexpr GameTime VerifyLimit = constants::OneSecond * 15;

	enum class VerifyResult : uint8
	{
		Verified,

		/// The login server does not let the client in.
		Refused,

		/// The realm has no connection to the login server.
		Unavailable
	};

	/// Answer to VerifySession.
	struct SessionVerified
	{
		static constexpr MessageId Id = MessageId::SessionVerified;

		/// If it is not Verified, the other fields mean nothing.
		VerifyResult result = VerifyResult::Unavailable;
		uint64 account = 0;
		uint8 gmLevel = 0;

		/// As BigNumber takes it.
		std::vector<uint8> sessionKey;
		std::vector<String> features;

		/// Rises with every client that is verified. To be passed on with OpenSession.
		uint64 verification = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(static_cast<uint8>(result)) << io::write<uint64>(account) << io::write<uint8>(gmLevel)
				<< io::write_dynamic_range<uint16>(sessionKey) << io::write<uint64>(verification);
			WriteList(writer, features);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			if (!(reader >> io::read<uint8>(value) >> io::read<uint64>(account) >> io::read<uint8>(gmLevel)
				>> io::read_container<uint16>(sessionKey) >> io::read<uint64>(verification)) || value > static_cast<uint8>(VerifyResult::Unavailable))
			{
				return false;
			}
			result = static_cast<VerifyResult>(value);
			return ReadList(reader, features);
		}
	};

	/// Request to the gate: is this client who it says it is? To be sent with VerifyLimit.
	struct VerifySession
	{
		static constexpr MessageId Id = MessageId::VerifySession;
		using Answer = SessionVerified;

		String account;
		uint32 clientSeed = 0;
		uint32 serverSeed = 0;
		SHA1Hash clientHash{};

		void Write(io::Writer& writer) const
		{
			writer << io::write_dynamic_range<uint8>(account) << io::write<uint32>(clientSeed) << io::write<uint32>(serverSeed) << io::write_range(clientHash);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return static_cast<bool>(reader >> io::read_container<uint8>(account) >> io::read<uint32>(clientSeed) >> io::read<uint32>(serverSeed) >> io::read_range(clientHash));
		}
	};

	/// Worker to gate: how full it is, and where players reach it. Sent at the start and after every change, but not more than
	/// once a second.
	struct WorkerLoad
	{
		static constexpr MessageId Id = MessageId::WorkerLoad;

		uint32 players = 0;
		uint32 maxPlayers = 0;

		/// Empty in a realm that is one process: the login server knows its address.
		String clientAddress;
		uint16 clientPort = 0;

		bool operator==(const WorkerLoad& other) const = default;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint32>(players) << io::write<uint32>(maxPlayers) << io::write_dynamic_range<uint8>(clientAddress) << io::write<uint16>(clientPort);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return static_cast<bool>(reader >> io::read<uint32>(players) >> io::read<uint32>(maxPlayers) >> io::read_container<uint8>(clientAddress) >> io::read<uint16>(clientPort));
		}
	};

	enum class WorkerState : uint8
	{
		Active,

		/// Gets no new players, those it has stay.
		Draining,

		/// Its connection is interrupted. Gets no new players until it is back.
		Away
	};

	/// Answer to ListWorkers.
	struct WorkerList
	{
		static constexpr MessageId Id = MessageId::WorkerList;

		struct Entry
		{
			WorkerId worker = 0;

			/// The name it logged in with, empty for the only process of a realm.
			String name;
			WorkerLoad load;
			WorkerState state = WorkerState::Active;

			bool operator==(const Entry& other) const = default;

			void Write(io::Writer& writer) const
			{
				writer << io::write<uint16>(worker) << io::write_dynamic_range<uint8>(name) << io::write<uint8>(static_cast<uint8>(state));
				load.Write(writer);
			}

			[[nodiscard]] bool Read(io::Reader& reader)
			{
				uint8 value = 0;
				if (!(reader >> io::read<uint16>(worker) >> io::read_container<uint8>(name) >> io::read<uint8>(value)) || value > static_cast<uint8>(WorkerState::Away))
				{
					return false;
				}
				state = static_cast<WorkerState>(value);
				return load.Read(reader);
			}
		};

		/// By number.
		std::vector<Entry> workers;

		void Write(io::Writer& writer) const { WriteList(writer, workers); }
		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, workers); }
	};

	/// Request to the gate: which workers are there?
	struct ListWorkers
	{
		static constexpr MessageId Id = MessageId::ListWorkers;
		using Answer = WorkerList;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Answer to DrainWorker and KeepWorker.
	struct WorkerOrderResult
	{
		static constexpr MessageId Id = MessageId::WorkerOrderResult;

		enum Type : uint8
		{
			Done,

			/// There is no such worker.
			Unknown,

			/// The only process of a realm takes its players itself.
			OwnProcess
		};

		uint8 result = Unknown;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(result); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(result)); }
	};

	/// Request to the gate: a worker is to get no new players. It is over when the process is replaced.
	struct DrainWorker
	{
		static constexpr MessageId Id = MessageId::DrainWorker;
		using Answer = WorkerOrderResult;

		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint16>(worker)); }
	};

	/// Request to the gate: a worker is to get players again.
	struct KeepWorker
	{
		static constexpr MessageId Id = MessageId::KeepWorker;
		using Answer = WorkerOrderResult;

		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint16>(worker)); }
	};
}
