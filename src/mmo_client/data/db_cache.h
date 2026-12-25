#pragma once

#include "base/typedefs.h"

#include "binary_io/writer.h"
#include "binary_io/reader.h"
#include "version.h"

#include "mmo_client/client_locale.h"

#include <functional>
#include <unordered_map>
#include <unordered_set>

#include "mmo_client/net/realm_connector.h"

namespace mmo
{
	class RealmConnector;

	template<typename T, game::client_realm_packet::Type RequestOpCode>
	class DBCache
	{
	public:
		typedef std::function<void(uint64 guid, const T&)> QueryCallback;

	public:
		DBCache(RealmConnector& realmConnector)
			: m_realmConnector(realmConnector)
		{
		}

	public:
		/// Returns the cached entry, or requests it from the server and returns nullptr. A query is
		/// sent at most once while it is in flight, so polling callers (tooltip retries, quest
		/// tracker refreshes) do not flood the server with duplicate queries.
		const T* Get(uint64 guid)
		{
			auto it = m_cache.find(guid);
			if (it != m_cache.end())
			{
				return &it->second;
			}

			// Only send a query if none is in flight for this entry yet
			if (m_inFlight.insert(guid).second)
			{
				// Send request to server asking for entry
				m_realmConnector.sendSinglePacket([guid](game::OutgoingPacket& packet)
					{
						packet.Start(RequestOpCode);
						packet
							<< io::write_packed_guid(guid);
						packet.Finish();
					});
			}

			return nullptr;
		}

		const T* Get(uint64 guid, QueryCallback&& callback)
		{
			auto it = m_cache.find(guid);
			if (it != m_cache.end())
			{
				callback(guid, it->second);
				return &it->second;
			}

			Get(guid);

			m_pendingRequests.insert(std::pair{ guid, callback });
			return nullptr;
		}

		[[nodiscard]] bool IsCached(uint64 guid) const
		{
			return m_cache.find(guid) != m_cache.end();
		}

		/// Stores a server answer and runs the callbacks waiting for it.
		void NotifyObjectResponse(uint64 guid, const T& object)
		{
			m_inFlight.erase(guid);

			m_cache[guid] = object;
			const T& objectRef = m_cache[guid];

			auto range = m_pendingRequests.equal_range(guid);
			for (auto i = range.first; i != range.second; ++i)
			{
				i->second(guid, objectRef);
			}

			m_pendingRequests.erase(range.first, range.second);
		}

		/// Marks a query as answered without data (e.g. unknown entry), so a later Get may query again.
		/// Callbacks stay registered and run if a later query succeeds.
		void NotifyQueryFailed(uint64 guid)
		{
			m_inFlight.erase(guid);
		}

		/// Forgets all in-flight queries, e.g. after the realm connection was left, as their answers
		/// will never arrive. The next Get for such an entry queries again.
		void ResetInFlightQueries()
		{
			m_inFlight.clear();
		}

		/// Forgets all entries, so that the next Get asks the server again. Callbacks stay registered.
		void Clear()
		{
			m_cache.clear();
			m_inFlight.clear();
		}

		void Serialize(io::Writer& writer)
		{
			// Write file format header
			constexpr uint32 header = 'CDBC';
			writer
				<< io::write<uint32>(header)
				<< io::write<uint32>(Revision)
				<< io::write<uint32>(static_cast<uint32>(GetClientLocale()));

			writer << io::write<uint32>(m_cache.size());
			for (auto& [id, object] : m_cache)
			{
				writer << io::write<uint64>(id);
				writer << object;
			}
		}

		bool Deserialize(io::Reader& reader)
		{
			// Read file format header
			uint32 header = 0;
			if (!(reader >> io::read<uint32>(header)) || header != static_cast<uint32>('CDBC'))
			{
				return false;
			}

			// Read build version number
			uint32 build = 0;
			if (!(reader >> io::read<uint32>(build)))
			{
				return false;
			}

			// If cache is incompatible with our version, refuse to load it
			if (build != Revision)
			{
				return false;
			}

			// Read the locale index the cache was written with
			uint32 locale = 0;
			if (!(reader >> io::read<uint32>(locale)))
			{
				return false;
			}

			// If the cache was written in a different locale, refuse to load it so the
			// client pulls fresh game data in its current locale from the server
			if (locale != static_cast<uint32>(GetClientLocale()))
			{
				return false;
			}

			// Read item count
			uint32 itemCount = 0;
			if (!(reader >> io::read<uint32>(itemCount)))
			{
				return false;
			}

			// Allow for efficient reading
			m_cache.reserve(itemCount);

			for (uint32 i = 0; i < itemCount; ++i)
			{
				uint64 id = 0;
				if (!(reader >> io::read<uint64>(id)))
				{
					return false;
				}

				// Read object entry
				reader >> m_cache[id];
			}

			return reader;
		}

		void ForEachCachedName(std::function<void(const T&)> callback) const
		{
			for (const auto& [id, value] : m_cache)
			{
				callback(value);
			}
		}

	private:
		RealmConnector& m_realmConnector;
		std::unordered_map<uint64, T> m_cache;
		std::unordered_multimap<uint64, QueryCallback> m_pendingRequests;
		std::unordered_set<uint64> m_inFlight;
	};
}
