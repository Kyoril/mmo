// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/macros.h"
#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"
#include "realm_link/worker_id.h"

#include <compare>
#include <optional>
#include <ostream>

namespace mmo
{
	/// The services of a realm. There is one of each.
	enum class ServiceId : uint8
	{
		/// Knows who is online, and where.
		Directory,

		/// Owns the chat channels.
		Channels,

		/// Owns the friend lists.
		Friends,

		/// Owns the guilds.
		Guilds,

		/// Owns the groups.
		Groups,

		/// Decides on which world node and in which shard a character plays.
		Placement,

		/// Owns what concerns the whole realm: message of the day, time of day, shutdown, switched features.
		Operations,

		/// Verifies clients, and knows how full the workers are.
		Gate,

		/// Removes what belongs to accounts the login server deleted. Has to stay the last one.
		Administration
	};

	/// The worker in a realm that is one process.
	constexpr WorkerId LocalWorker = 1;

	/// Where a message comes from or goes to: a service, a worker or the REST API.
	class Endpoint final
	{
	public:
		/// Gets the endpoint of a service.
		[[nodiscard]] static constexpr Endpoint Service(const ServiceId service) { return Endpoint(Kind::Service, static_cast<uint16>(service)); }

		/// Gets the endpoint of a worker.
		[[nodiscard]] static constexpr Endpoint Worker(const WorkerId worker) { return Endpoint(Kind::Worker, worker); }

		/// Gets the endpoint of the REST API. It asks others, nobody sends it anything but answers.
		[[nodiscard]] static constexpr Endpoint Rest() { return Endpoint(Kind::Rest, 0); }

		/// Whether this is a worker.
		[[nodiscard]] constexpr bool IsWorker() const { return m_kind == Kind::Worker; }

		/// Gets the id of the worker. Only for a worker.
		[[nodiscard]] constexpr WorkerId GetWorker() const
		{
			ASSERT(IsWorker());
			return m_id;
		}

		constexpr auto operator<=>(const Endpoint&) const = default;

		/// Writes the endpoint into a message to another process.
		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(m_kind) << io::write<uint16>(m_id);
		}

		/// Reads what Write wrote.
		/// @returns nothing if there is no such endpoint.
		[[nodiscard]] static std::optional<Endpoint> Read(io::Reader& reader)
		{
			uint8 kind = 0;
			uint16 id = 0;
			if (!(reader >> io::read<uint8>(kind) >> io::read<uint16>(id)))
			{
				return std::nullopt;
			}

			switch (static_cast<Kind>(kind))
			{
			case Kind::Service:
				return id <= static_cast<uint16>(ServiceId::Administration) ? std::optional(Service(static_cast<ServiceId>(id))) : std::nullopt;
			case Kind::Worker:
				return Worker(id);
			case Kind::Rest:
				return Rest();
			default:
				return std::nullopt;
			}
		}

		/// Writes the endpoint in readable form for the log.
		friend std::ostream& operator<<(std::ostream& stream, const Endpoint& endpoint)
		{
			switch (endpoint.m_kind)
			{
			case Kind::Service:
				return stream << "service " << endpoint.m_id;
			case Kind::Worker:
				return stream << "worker " << endpoint.m_id;
			default:
				return stream << "REST API";
			}
		}

	private:
		enum class Kind : uint8
		{
			Service,
			Worker,
			Rest
		};

		constexpr Endpoint(const Kind kind, const uint16 id)
			: m_kind(kind)
			, m_id(id)
		{
		}

	private:
		Kind m_kind;
		uint16 m_id;
	};
}
