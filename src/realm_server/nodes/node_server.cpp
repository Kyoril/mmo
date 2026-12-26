// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "node_server.h"

#include "node_messages.h"

#include "log/default_log_levels.h"

#include <limits>

namespace mmo
{
	namespace
	{
		constexpr Endpoint PlacementEndpoint = Endpoint::Service(ServiceId::Placement);

		void WriteTimeOfDay(auth::OutgoingPacket& packet, const GameTime timeOfDay, const uint32 transitionMs)
		{
			packet.Start(auth::realm_world_packet::TimeOfDay);
			packet << io::write<uint64>(timeOfDay) << io::write<uint32>(transitionMs);
			packet.Finish();
		}

		void WriteSwitch(auth::OutgoingPacket& packet, const game::Subsystem subsystem, const bool isEnabled)
		{
			packet.Start(auth::realm_world_packet::SetSubsystemEnabled);
			packet << io::write<uint8>(subsystem) << io::write<uint8>(isEnabled);
			packet.Finish();
		}

		void WriteShutdown(auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::Shutdown);
			packet.Finish();
		}
	}

	NodeServer::NodeServer(MessageBus& bus, LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, const size_t maxNodes, NonceGenerator generate,
		MemberNumbers numbers, const uint64 firstLink)
		: m_bus(bus)
		, m_generate(std::move(generate))
		, m_server(port, std::move(lookup), std::move(now), { LinkKind::Node, {}, std::move(numbers), std::numeric_limits<uint64>::max() - 1, maxNodes },
			[this](const uint64 number, auth::IncomingPacket& packet) { return OnReceived(number, packet); })
		, m_nextLink(firstLink)
	{
		m_server.joined.connect([this](const LinkMember& node) { OnJoined(node); });
		m_server.adopted.connect([this](const LinkMember& node) { OnReturned(node); });
		m_server.lost.connect([this](const uint64 node) { OnLost(node); });
		m_bus.Handle<NodeLinkLost>(PlacementEndpoint, [this](const Endpoint sender, const NodeLinkLost& message)
		{
			if (sender.IsWorker())
			{
				OnLinkLost(message.node, sender.GetWorker(), message.link);
			}
		});
		m_bus.Handle<WorkerNodes>(PlacementEndpoint, [this](const Endpoint sender, const WorkerNodes& message)
		{
			if (sender.IsWorker())
			{
				OnWorkerNodes(sender.GetWorker(), message.nodes);
			}
		});
	}

	NodeServer::~NodeServer()
	{
		// Whoever ends for good has said so before. This may be a start that has failed.
		Stop(false);
	}

	void NodeServer::AddWorker(const WorkerId worker, const String& address, const uint16 port)
	{
		m_workers[worker] = { address, port };
		m_server.ForEach([this, worker](const LinkMember& node, LinkSession&)
		{
			if (IsReady(node.number))
			{
				Link(node, worker);
				SendWorkers(node.number);
			}
		});
	}

	void NodeServer::AddReturnedWorker(const WorkerId worker, const String& address, const uint16 port)
	{
		m_workers[worker] = { address, port };
		m_silentWorkers.insert(worker);
	}

	void NodeServer::Open(const std::vector<NodeId>& awaited)
	{
		m_isGathering = false;
		for (auto& [worker, links] : m_workerLinks)
		{
			std::erase_if(links, [&](const auto& entry)
			{
				const NodeId node = entry.first;
				if (m_server.FindMember(node) || std::ranges::find(awaited, node) != awaited.end())
				{
					return false;
				}
				m_bus.Send(PlacementEndpoint, Endpoint::Worker(worker), NodeGone{ node });
				return true;
			});
		}

		// First all characters: what is kept of one may be on another node.
		std::vector<NodeId> ready;
		m_server.ForEach([this, &ready](const LinkMember& node, LinkSession&)
		{
			if (IsReady(node.number))
			{
				ready.push_back(node.number);
			}
		});
		for (const NodeId node : ready)
		{
			ReportCharacters(node);
		}
		for (const NodeId node : ready)
		{
			ReportKept(node);
			SendWorkers(node);
		}
	}

	void NodeServer::OnMissing(const NodeId node)
	{
		for (auto& [worker, links] : m_workerLinks)
		{
			links.erase(node);
		}
		for (const auto& [worker, place] : m_workers)
		{
			m_bus.Send(PlacementEndpoint, Endpoint::Worker(worker), NodeGone{ node });
		}
	}

	bool NodeServer::IsReady(const NodeId node) const
	{
		const auto it = m_returned.find(node);
		return it == m_returned.end() || it->second.report.isLast;
	}

	void NodeServer::RemoveWorker(const WorkerId worker)
	{
		m_workers.erase(worker);
		m_silentWorkers.erase(worker);
		m_workerLinks.erase(worker);
		std::erase_if(m_pairs, [worker](const auto& entry) { return entry.first.second == worker; });
		m_server.ForEach([this](const LinkMember& node, LinkSession&) { SendWorkers(node.number); });
	}

	std::optional<NodeServer::Description> NodeServer::Find(const NodeId node) const
	{
		const LinkMember* const member = m_server.FindMember(node);
		return member ? std::optional(Description{ node, member->credentials.name, !member->publicAddress.empty() }) : std::nullopt;
	}

	template<class Predicate>
	std::optional<NodeId> NodeServer::FindIf(Predicate isWanted) const
	{
		std::optional<NodeId> found;
		m_server.ForEach([&isWanted, &found](const LinkMember& node, LinkSession&)
		{
			if (isWanted(node))
			{
				found = node.number;
			}
		});
		return found;
	}

	std::optional<NodeId> NodeServer::FindByName(const String& name) const
	{
		return FindIf([&name](const LinkMember& node) { return node.credentials.name == name; });
	}

	std::optional<NodeId> NodeServer::FindRegistered(const uint64 id) const
	{
		return FindIf([id](const LinkMember& node) { return node.credentials.id == id; });
	}

	void NodeServer::Remove(const NodeId node)
	{
		m_server.GiveUp(node, "it was removed");
	}

	void NodeServer::StopNode(const NodeId node)
	{
		SendTo(node, &WriteShutdown);
	}

	void NodeServer::RequestShard(const NodeId node, const InstanceId id, const MapId mapId)
	{
		SendTo(node, [&id, mapId](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::CreateShard);
			packet << id << io::write<uint32>(mapId);
			packet.Finish();
		});
	}

	void NodeServer::CloseShard(const NodeId node, const InstanceId id)
	{
		SendReset(node, id, false);
	}

	void NodeServer::EndShard(const NodeId node, const InstanceId id)
	{
		SendEnd(node, id, true);
	}

	void NodeServer::ResumeShard(const NodeId node, const InstanceId id)
	{
		SendEnd(node, id, false);
	}

	void NodeServer::ForceCloseShard(const NodeId node, const InstanceId id)
	{
		SendReset(node, id, true);
	}

	void NodeServer::SendReset(const NodeId node, const InstanceId& id, const bool isForced)
	{
		SendTo(node, [&id, isForced](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::ResetInstance);
			packet << id << io::write<uint8>(isForced);
			packet.Finish();
		});
	}

	void NodeServer::SendEnd(const NodeId node, const InstanceId& id, const bool hasEnded)
	{
		SendTo(node, [&id, hasEnded](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::EndShard);
			packet << id << io::write<uint8>(hasEnded);
			packet.Finish();
		});
	}

	void NodeServer::SendTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs)
	{
		m_server.ForEach([timeOfDay, transitionMs](const LinkMember&, LinkSession& session)
		{
			session.SendPacket([timeOfDay, transitionMs](auth::OutgoingPacket& packet) { WriteTimeOfDay(packet, timeOfDay, transitionMs); });
		});
	}

	void NodeServer::SwitchSubsystem(const game::Subsystem subsystem, const bool isEnabled)
	{
		m_server.ForEach([subsystem, isEnabled](const LinkMember&, LinkSession& session)
		{
			session.SendPacket([subsystem, isEnabled](auth::OutgoingPacket& packet) { WriteSwitch(packet, subsystem, isEnabled); });
		});
	}

	void NodeServer::SendTimeOfDayTo(const NodeId node, const GameTime timeOfDay)
	{
		SendTo(node, [timeOfDay](auth::OutgoingPacket& packet) { WriteTimeOfDay(packet, timeOfDay, 0); });
	}

	void NodeServer::SwitchSubsystemOf(const NodeId node, const game::Subsystem subsystem, const bool isEnabled)
	{
		SendTo(node, [subsystem, isEnabled](auth::OutgoingPacket& packet) { WriteSwitch(packet, subsystem, isEnabled); });
	}

	void NodeServer::WriteKept(const NodeId node, const KeptStay& kept, const uint64 session)
	{
		SendTo(node, [&kept, session](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::WriteKept);
			kept.Write(packet);
			packet << io::write<uint64>(session);
			packet.Finish();
		});
	}

	void NodeServer::ForgetKept(const NodeId node, const KeptStay& kept)
	{
		SendTo(node, [&kept](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::ForgetKept);
			kept.Write(packet);
			packet.Finish();
		});
	}

	void NodeServer::StopAll()
	{
		m_server.ForEach([](const LinkMember&, LinkSession& session) { session.SendPacket(&WriteShutdown); });
	}

	void NodeServer::OnJoined(const LinkMember& node)
	{
		ILOG("World node " << node.credentials.name << (node.publicAddress.empty()
			? String(" gets its players through the realm")
			: " gets its players at " + node.publicAddress + ":" + std::to_string(node.publicPort)));

		// The workers first: they have to know the node before anybody is placed there.
		for (const auto& [worker, place] : m_workers)
		{
			if (!m_silentWorkers.contains(worker))
			{
				Link(node, worker);
			}
		}
		loggedIn(node);
		SendWorkers(node.number);
	}

	void NodeServer::OnReturned(const LinkMember& node)
	{
		m_returned[node.number] = {};
		returned(node);
	}

	PacketParseResult NodeServer::OnReport(const NodeId node, auth::IncomingPacket& packet)
	{
		NodeReport part;
		if (!part.Read(packet) || IsReady(node))
		{
			return PacketParseResult::Disconnect;
		}

		NodeReport& report = m_returned.at(node).report;
		report.Append(std::move(part));
		if (!report.isLast)
		{
			return PacketParseResult::Pass;
		}

		ILOG("World node " << node << " has returned with " << report.instances.size() << " instances and " << report.characters.size() << " characters");
		std::set<InstanceId>& instances = m_instances[node];
		for (const NodeReport::Instance& instance : report.instances)
		{
			instances.insert(instance.id);
			instanceReturned(node, instance.id, instance.map);
		}
		instanceCountChanged(node, static_cast<uint32>(instances.size()));

		// Also those that end now: the node says what it keeps from them.
		for (const NodeReport::Link& link : report.links)
		{
			linked(node, link.worker, link.link);
		}

		const LinkMember& member = *m_server.FindMember(node);
		for (const auto& [worker, place] : m_workers)
		{
			if (!m_silentWorkers.contains(worker))
			{
				LinkAgain(member, worker);
			}
		}
		if (!m_isGathering)
		{
			ReportCharacters(node);
			ReportKept(node);
			SendWorkers(node);
		}
		reported(node);
		return PacketParseResult::Pass;
	}

	void NodeServer::OnWorkerNodes(const WorkerId worker, const std::vector<std::pair<NodeId, uint64>>& nodes)
	{
		if (m_silentWorkers.erase(worker) == 0)
		{
			return;
		}

		m_workerLinks[worker] = { nodes.begin(), nodes.end() };
		m_server.ForEach([this, worker](const LinkMember& node, LinkSession&)
		{
			if (IsReady(node.number))
			{
				LinkAgain(node, worker);
			}
		});
	}

	void NodeServer::LinkAgain(const LinkMember& node, const WorkerId worker)
	{
		uint64 ofWorker = 0;
		if (const auto links = m_workerLinks.find(worker); links != m_workerLinks.end())
		{
			if (const auto taken = links->second.extract(node.number))
			{
				ofWorker = taken.mapped();
			}
		}

		if (const auto it = m_returned.find(node.number); it != m_returned.end())
		{
			const std::vector<NodeReport::Link>& links = it->second.report.links;
			const auto same = std::ranges::find_if(links, [worker, ofWorker](const NodeReport::Link& link) { return link.worker == worker && link.link == ofWorker; });
			if (same != links.end() && !it->second.lostLinks.contains(ofWorker))
			{
				m_pairs[{ node.number, worker }] = { ofWorker, same->secret };
				return;
			}
		}
		Link(node, worker);
	}

	void NodeServer::ReportCharacters(const NodeId node)
	{
		const auto it = m_returned.find(node);
		if (it == m_returned.end())
		{
			return;
		}

		// What both sides still have in common is up to the worker: the character may have left since the report.
		std::map<WorkerId, uint64> ending;
		for (const NodeReport::Link& link : it->second.report.links)
		{
			const auto pair = m_pairs.find({ node, link.worker });
			if (pair == m_pairs.end() || pair->second.link != link.link)
			{
				ending[link.worker] = link.link;
			}
		}
		for (const NodeReport::Character& entry : it->second.report.characters)
		{
			if (const auto link = ending.find(entry.worker); link != ending.end())
			{
				characterLeft(node, entry.worker, link->second, { entry.character, entry.stay });
			}
		}
	}

	void NodeServer::ReportKept(const NodeId node)
	{
		const auto returned = m_returned.extract(node);
		if (returned.empty())
		{
			return;
		}
		for (const auto& [character, stay] : returned.mapped().report.kept)
		{
			keptReturned(node, { character, stay });
		}
	}

	void NodeServer::OnLost(const NodeId node)
	{
		std::erase_if(m_pairs, [node](const auto& entry) { return entry.first.first == node; });
		m_instances.erase(node);
		m_returned.erase(node);
		OnMissing(node);
		lost(node);
	}

	void NodeServer::Link(const LinkMember& node, const WorkerId worker)
	{
		Pair pair;
		if (!m_generate(pair.secret))
		{
			ELOG("There is no secure randomness, world node " << node.credentials.name << " and worker " << worker << " are not linked");
			m_pairs.erase({ node.number, worker });
			return;
		}

		pair.link = m_nextLink++;
		m_pairs[{ node.number, worker }] = pair;
		linked(node.number, worker, pair.link);
		m_bus.Send(PlacementEndpoint, Endpoint::Worker(worker),
			NodeKnown{ node.number, pair.link, node.credentials.name, node.publicAddress, node.publicPort, pair.secret });
	}

	void NodeServer::OnLinkLost(const NodeId node, const WorkerId worker, const uint64 link)
	{
		// Until both have reported it is not decided whether the link goes on.
		if (const auto links = m_workerLinks.find(worker); links != m_workerLinks.end())
		{
			std::erase_if(links->second, [node, link](const auto& entry) { return entry.first == node && entry.second == link; });
		}

		// The other one reports it as well, but by then they have a new link.
		const auto it = m_pairs.find({ node, worker });
		const LinkMember* const member = m_server.FindMember(node);
		if (it == m_pairs.end() || it->second.link != link || !member)
		{
			return;
		}

		WLOG("World node " << member->credentials.name << " and worker " << worker << " have lost each other, they get a new link");
		Link(*member, worker);
		SendWorkers(node);
	}

	void NodeServer::SendWorkers(const NodeId node)
	{
		if (m_isGathering || !IsReady(node))
		{
			return;
		}

		std::vector<std::pair<WorkerId, const Pair*>> links;
		for (const auto& [worker, place] : m_workers)
		{
			if (const auto it = m_pairs.find({ node, worker }); it != m_pairs.end())
			{
				links.emplace_back(worker, &it->second);
			}
		}

		SendTo(node, [this, &links](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_world_packet::Workers);
			packet << io::write<uint16>(links.size());
			for (const auto& [worker, pair] : links)
			{
				const WorkerPlace& place = m_workers.at(worker);
				packet << io::write<uint16>(worker) << io::write<uint64>(pair->link) << io::write_dynamic_range<uint8>(place.address)
					<< io::write<uint16>(place.port) << io::write_range(pair->secret);
			}
			packet.Finish();
		});
	}

	PacketParseResult NodeServer::OnReceived(const NodeId node, auth::IncomingPacket& packet)
	{
		switch (packet.GetId())
		{
		case auth::world_realm_packet::PropagateMapList:
			return OnMaps(node, packet);
		case auth::world_realm_packet::InstanceCreated:
		case auth::world_realm_packet::InstanceDestroyed:
		case auth::world_realm_packet::ShardCreateFailed:
			return OnInstance(node, packet);
		case auth::world_realm_packet::WorkerLinkLost:
		{
			WorkerLinkReport report;
			if (!report.Read(packet))
			{
				return PacketParseResult::Disconnect;
			}
			if (const auto it = m_returned.find(node); it != m_returned.end())
			{
				it->second.lostLinks.insert(report.link);
			}
			linkReported(node, report);
			OnLinkLost(node, report.worker, report.link);
			return PacketParseResult::Pass;
		}
		case auth::world_realm_packet::NodeReport:
			return OnReport(node, packet);
		case auth::world_realm_packet::KeptWritten:
		{
			KeptStay kept;
			if (!kept.Read(packet))
			{
				return PacketParseResult::Disconnect;
			}
			keptWritten(node, kept);
			return PacketParseResult::Pass;
		}
		default:
			WLOG("World node " << node << " sent packet " << static_cast<uint32>(packet.GetId()) << ", which is for a worker");
			return PacketParseResult::Pass;
		}
	}

	PacketParseResult NodeServer::OnMaps(const NodeId node, auth::IncomingPacket& packet)
	{
		std::vector<MapId> maps;
		uint32 capacity = 0;
		if (!(packet >> io::read_container<uint16>(maps) >> io::read<uint32>(capacity)))
		{
			return PacketParseResult::Disconnect;
		}

		hostingChanged(node, maps, capacity);
		instanceCountChanged(node, static_cast<uint32>(m_instances[node].size()));
		return PacketParseResult::Pass;
	}

	PacketParseResult NodeServer::OnInstance(const NodeId node, auth::IncomingPacket& packet)
	{
		InstanceId id;
		if (!(packet >> id))
		{
			return PacketParseResult::Disconnect;
		}

		if (packet.GetId() == auth::world_realm_packet::ShardCreateFailed)
		{
			ELOG("World node " << node << " could not create shard " << id);
			shardFailed(id);
			return PacketParseResult::Pass;
		}

		const bool isCreated = packet.GetId() == auth::world_realm_packet::InstanceCreated;
		std::set<InstanceId>& instances = m_instances[node];
		if (isCreated)
		{
			instances.insert(id);
		}
		else
		{
			instances.erase(id);
		}
		ILOG("World node " << node << (isCreated ? " hosts the new instance " : " has closed instance ") << id);
		instanceCountChanged(node, static_cast<uint32>(instances.size()));
		(isCreated ? shardOpened : shardClosed)(id);
		return PacketParseResult::Pass;
	}
}
