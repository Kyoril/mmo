// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "save_keeper.h"

#include "log/default_log_levels.h"

#include <iterator>
#include <utility>

namespace mmo
{
	SaveKeeper::SaveKeeper(SendToHub sendToHub, SendToWorker sendToWorker)
		: m_sendToHub(std::move(sendToHub))
		, m_sendToWorker(std::move(sendToWorker))
	{
	}

	uint64 SaveKeeper::Save(const uint64 character, const WorkerId worker, const CharacterStay& stay, const uint8 opCode, const uint32 quest, std::vector<char> content)
	{
		const UnwrittenSaves::Save& save = m_saves.Add(character, worker, stay, opCode, quest, std::move(content));
		m_sendToWorker(worker, [character, &save](auth::OutgoingPacket& packet) { UnwrittenSaves::Write(packet, character, save); });
		return save.number;
	}

	void SaveKeeper::Clear()
	{
		m_saves.Clear();
		m_orders.clear();
		m_workers.clear();
	}

	void SaveKeeper::OnWorkerLinked(const WorkerId worker)
	{
		m_workers.insert(worker);
		for (auto& [kept, order] : m_orders)
		{
			if (order.worker == 0)
			{
				Assign(kept, order);
			}
		}
	}

	void SaveKeeper::OnWorkerLost(const WorkerId worker, const uint64 link)
	{
		m_workers.erase(worker);
		const WorkerLinkReport report{ worker, link, m_saves.GetStaysOf(worker) };
		m_saves.SetLeft(worker);
		m_sendToHub([&report](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::WorkerLinkLost);
			report.Write(packet);
			packet.Finish();
		});

		for (auto& [kept, order] : m_orders)
		{
			if (order.worker == worker)
			{
				Assign(kept, order);
			}
		}
	}

	void SaveKeeper::AddUnconfirmed(std::vector<NodeReport::Character>& characters) const
	{
		std::set<uint64> known;
		for (const NodeReport::Character& entry : characters)
		{
			known.insert(entry.character);
		}
		for (const NodeReport::Character& entry : m_saves.GetUnconfirmed())
		{
			if (!known.contains(entry.character))
			{
				characters.push_back(entry);
			}
		}
	}

	std::optional<PacketParseResult> SaveKeeper::HandleHubPacket(auth::IncomingPacket& packet)
	{
		const bool isWrite = packet.GetId() == auth::realm_world_packet::WriteKept;
		if (!isWrite && packet.GetId() != auth::realm_world_packet::ForgetKept)
		{
			return std::nullopt;
		}

		KeptStay kept;
		uint64 session = 0;
		if (!kept.Read(packet) || (isWrite && !(packet >> io::read<uint64>(session))))
		{
			return PacketParseResult::Disconnect;
		}

		const Orders::key_type key(kept.character, kept.stay);
		if (isWrite)
		{
			Order& order = m_orders[key];
			order.session = session;
			Assign(key, order);
		}
		else
		{
			m_orders.erase(key);
			m_saves.Forget(kept.character, kept.stay);
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult SaveKeeper::OnKeptSavesDone(const WorkerId worker, auth::IncomingPacket& packet)
	{
		KeptStay kept;
		uint64 session = 0;
		if (!kept.Read(packet) || !(packet >> io::read<uint64>(session)))
		{
			return PacketParseResult::Disconnect;
		}

		const auto order = m_orders.find({ kept.character, kept.stay });
		if (order == m_orders.end() || order->second.worker != worker || order->second.session != session)
		{
			return PacketParseResult::Pass;
		}

		m_orders.erase(order);
		m_saves.Forget(kept.character, kept.stay);
		m_sendToHub([&kept](auth::OutgoingPacket& done)
		{
			done.Start(auth::world_realm_packet::KeptWritten);
			kept.Write(done);
			done.Finish();
		});
		return PacketParseResult::Pass;
	}

	void SaveKeeper::Assign(const Orders::key_type& kept, Order& order)
	{
		const auto& [character, stay] = kept;
		if (m_workers.empty())
		{
			WLOG("There is no worker to write what is kept of character " << character);
			order.worker = 0;
			return;
		}

		// A lost worker leaves thousands of characters behind, the others share them.
		order.worker = *std::next(m_workers.begin(), static_cast<std::ptrdiff_t>(character % m_workers.size()));
		KeptSaves saves{ { character, stay }, order.session, {} };
		for (UnwrittenSaves::Save& save : m_saves.Get(character, stay))
		{
			saves.saves.push_back({ save.opCode, std::move(save.content) });
		}
		m_sendToWorker(order.worker, [&saves](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::KeptSaves);
			saves.Write(packet);
			packet.Finish();
		});
	}
}
