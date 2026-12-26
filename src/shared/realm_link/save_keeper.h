// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "kept_saves.h"
#include "node_report.h"
#include "unwritten_saves.h"

#include "auth_protocol/auth_protocol.h"
#include "base/non_copyable.h"
#include "network/connection.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace mmo
{
	/// Sends the saves of a world node, and keeps them until the realm is done with them. If the worker they were sent to is lost, the
	/// hub is told, and another worker writes them as soon as the hub says so.
	class SaveKeeper final : public NonCopyable
	{
	public:
		using WritePacket = std::function<void(auth::OutgoingPacket& packet)>;
		using SendToHub = std::function<void(const WritePacket& write)>;
		using SendToWorker = std::function<void(WorkerId worker, const WritePacket& write)>;

	public:
		explicit SaveKeeper(SendToHub sendToHub, SendToWorker sendToWorker);

	public:
		/// Sends a save to the worker of a character. If the worker is lost already, it is only kept.
		/// @param opCode,quest,content See UnwrittenSaves::Save.
		/// @returns The number of the save.
		uint64 Save(uint64 character, WorkerId worker, const CharacterStay& stay, uint8 opCode, uint32 quest, std::vector<char> content);

		/// The realm is done with a save.
		/// @returns What kind it was, or nothing if a newer one has replaced it.
		std::optional<uint8> OnSaveDone(const uint64 character, const uint64 number) { return m_saves.Remove(character, number); }

		/// Another hub has let the node in. The realm these saves were for is gone.
		void Clear();

		/// There is a link to a worker.
		void OnWorkerLinked(WorkerId worker);

		/// The link to a worker is given up. To be called after its characters have been saved and removed.
		void OnWorkerLost(WorkerId worker, uint64 link);

		/// Takes the orders of the hub about what is kept.
		/// @returns Nothing if the packet is something else.
		std::optional<PacketParseResult> HandleHubPacket(auth::IncomingPacket& packet);

		/// A worker has written what was kept of a character.
		PacketParseResult OnKeptSavesDone(WorkerId worker, auth::IncomingPacket& packet);

		/// Gets the stays whose worker was lost before their saves were confirmed, for a new hub.
		[[nodiscard]] std::vector<std::pair<uint64, CharacterStay>> GetLeft() const { return m_saves.GetLeft(); }

		/// Adds the characters that have left the node, but whose worker has not confirmed everything yet, for a new hub. If that worker is lost
		/// as well, nobody else knows them.
		/// @param characters Those on the node. They are not added again.
		void AddUnconfirmed(std::vector<NodeReport::Character>& characters) const;

		/// Gets the number of saves the realm is not done with.
		[[nodiscard]] size_t GetCount() const { return m_saves.GetCount(); }

	private:
		/// An order of the hub to have something written.
		struct Order
		{
			/// The session number to write with.
			uint64 session = 0;

			/// Who writes it, or 0 while there is no worker.
			WorkerId worker = 0;
		};

		using Orders = std::map<std::pair<uint64, CharacterStay>, Order>;

	private:
		/// Gives an order to one of the workers.
		void Assign(const Orders::key_type& kept, Order& order);

	private:
		SendToHub m_sendToHub;
		SendToWorker m_sendToWorker;
		UnwrittenSaves m_saves;
		std::set<WorkerId> m_workers;
		Orders m_orders;
	};
}
