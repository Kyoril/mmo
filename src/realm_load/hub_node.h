// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/signal.h"
#include "game/game.h"
#include "realm_link/link_client.h"

#include <functional>
#include <map>
#include <vector>

namespace mmo
{
	/// Plays what the hub sees of a world node: maps and instances. Characters come from played workers, which tell it who is
	/// where, so there are no links to workers.
	///
	/// Main thread only.
	class HubNode final : public NonCopyable
	{
	public:
		/// The hub has let the node in.
		signal<void(uint64 number)> ready;

		/// The hub has forgotten the node.
		signal<void()> lost;

	public:
		/// @param now Gets the current time.
		/// @param maps The maps the node offers.
		/// @param capacity How many players it offers to carry.
		explicit HubNode(asio::io_service& io, std::function<GameTime()> now, std::vector<uint32> maps, uint32 capacity);

	public:
		/// Connects, and goes on trying until the hub lets the node in.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash) { m_client.Login(address, port, name, passwordHash); }

		/// Checks the connection. To be called several times a second.
		void Update() { m_client.Update(); }

		/// A character has come to an instance.
		void Enter(const InstanceId& instance);

		/// A character has left an instance.
		void Leave(const InstanceId& instance);

	private:
		struct Instance
		{
			uint32 map = 0;
			uint32 players = 0;

			/// The hub wants it gone as soon as nobody is inside.
			bool isEnding = false;
		};

	private:
		PacketParseResult OnReceived(auth::IncomingPacket& packet);
		PacketParseResult OnCreateShard(auth::IncomingPacket& packet);
		PacketParseResult OnEndShard(auth::IncomingPacket& packet);
		PacketParseResult OnResetInstance(auth::IncomingPacket& packet);

		void AnnounceMaps() const;

		/// Tells a new hub what this node has.
		void ReportToHub();
		void SendInstancePacket(uint8 opCode, const InstanceId& instance) const;
		void DestroyIfUnused(const InstanceId& instance);

	private:
		std::vector<uint32> m_maps;
		uint32 m_capacity;
		std::map<InstanceId, Instance> m_instances;
		LinkClient m_client;
	};
}
