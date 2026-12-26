// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_links.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	namespace
	{
		/// A worker as the hub announces it.
		struct KnownWorker
		{
			uint64 link = 0;
			String address;
			uint16 port = 0;
			game::NodeKey secret{};
		};
	}

	RealmLinks::RealmLinks(asio::io_service& io, std::function<GameTime()> now)
		: m_io(io)
		, m_now(std::move(now))
		, m_hub(io, m_now, LinkKind::Node, {}, LoginInterval, [this](auth::IncomingPacket& packet) { return OnHubPacket(packet); })
	{
		m_hub.ready.connect([this](const uint64 node) { OnHubReady(node); });
		m_hub.lost.connect([this]()
		{
			if (!m_onLeft)
			{
				hubLost();
			}
		});
		m_hub.adopted.connect([this](uint64)
		{
			if (!m_onLeft)
			{
				adopted();
			}
		});
		m_hub.replaced.connect([this]() { OnRealmReplaced(); });
	}

	RealmLinks::~RealmLinks()
	{
		Stop();
	}

	void RealmLinks::SetHandlers(HubHandler hub, WorkerHandler worker)
	{
		m_hubHandler = std::move(hub);
		m_workerHandler = std::move(worker);
	}

	void RealmLinks::Login(const String& address, const uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicAddress, const uint16 publicPort)
	{
		m_address = address;
		m_port = port;
		m_hub.Login(address, port, name, passwordHash, publicAddress, publicPort);
	}

	std::vector<NodeReport::Link> RealmLinks::GetWorkerLinks() const
	{
		std::vector<NodeReport::Link> links;
		for (const auto& [worker, pair] : m_workers)
		{
			links.push_back({ worker, pair->GetSettings().link, pair->GetSettings().secret });
		}
		return links;
	}

	bool RealmLinks::IsConnected(const WorkerId worker) const
	{
		const auto it = m_workers.find(worker);
		return it != m_workers.end() && it->second->IsConnected();
	}

	void RealmLinks::Flush(const WorkerId worker)
	{
		if (const auto it = m_workers.find(worker); it != m_workers.end())
		{
			it->second->GetSession().Flush();
		}
	}

	void RealmLinks::Update()
	{
		m_hub.Update();

		std::vector<WorkerId> gone;
		for (const auto& [worker, pair] : m_workers)
		{
			if (!pair->Update())
			{
				gone.push_back(worker);
			}
		}
		for (const WorkerId worker : gone)
		{
			WLOG("The link to worker " << worker << " is given up");
			RemoveWorker(worker);
		}

		UpdateLeaving();
	}

	void RealmLinks::UpdateLeaving()
	{
		const GameTime now = m_now();
		std::erase_if(m_leaving, [now](const Leaving& leaving)
		{
			if (leaving.pair->Update() && !leaving.pair->GetSession().IsConfirmed() && now < leaving.deadline)
			{
				return false;
			}
			if (!leaving.pair->GetSession().IsConfirmed())
			{
				ELOG("Worker " << leaving.pair->GetSettings().otherNumber << " has not confirmed everything, something may be lost");
			}
			leaving.pair->Leave();
			return true;
		});

		if (m_onLeft && m_leaving.empty())
		{
			const LinkSession* const hub = m_hub.GetSession();
			if (!hub || hub->IsConfirmed() || now >= m_leaveDeadline)
			{
				m_hub.Stop();
				const std::function<void()> done = std::exchange(m_onLeft, nullptr);
				done();
			}
		}
	}

	void RealmLinks::Leave(const GameTime limit, std::function<void()> done)
	{
		SendWorkersOff(limit);
		m_leaveDeadline = m_now() + limit;
		m_onLeft = std::move(done);
	}

	void RealmLinks::Stop()
	{
		for (const auto& [worker, pair] : m_workers)
		{
			pair->Leave();
		}
		for (const Leaving& leaving : m_leaving)
		{
			leaving.pair->Leave();
		}
		m_workers.clear();
		m_leaving.clear();
		m_onLeft = nullptr;
		m_hub.Stop();
	}

	void RealmLinks::SendWorkersOff(const GameTime limit)
	{
		for (auto& [worker, pair] : m_workers)
		{
			m_leaving.push_back({ std::move(pair), m_now() + limit });
		}
		m_workers.clear();
	}

	void RealmLinks::OnHubReady(const uint64 node)
	{
		m_number = node;
		if (!m_onLeft)
		{
			loggedIn();
		}
	}

	void RealmLinks::OnRealmReplaced()
	{
		if (!m_onLeft)
		{
			realmReplaced();
			SendWorkersOff(FarewellLimit);
		}
	}

	PacketParseResult RealmLinks::OnHubPacket(auth::IncomingPacket& packet)
	{
		if (packet.GetId() == auth::realm_world_packet::Workers)
		{
			return OnWorkers(packet);
		}
		return m_hubHandler && !m_onLeft ? m_hubHandler(packet) : PacketParseResult::Pass;
	}

	PacketParseResult RealmLinks::OnWorkers(auth::IncomingPacket& packet)
	{
		uint16 count = 0;
		packet >> io::read<uint16>(count);
		std::map<WorkerId, KnownWorker> known;
		for (uint16 i = 0; i < count && packet; ++i)
		{
			WorkerId worker = 0;
			KnownWorker entry;
			packet >> io::read<uint16>(worker) >> io::read<uint64>(entry.link) >> io::read_container<uint8>(entry.address) >> io::read<uint16>(entry.port) >> io::read_range(entry.secret);
			known[worker] = std::move(entry);
		}
		if (!packet)
		{
			return PacketParseResult::Disconnect;
		}
		if (m_onLeft)
		{
			return PacketParseResult::Pass;
		}

		std::vector<WorkerId> gone;
		for (const auto& [worker, pair] : m_workers)
		{
			if (const auto it = known.find(worker); it == known.end() || it->second.link != pair->GetSettings().link)
			{
				gone.push_back(worker);
			}
		}
		for (const WorkerId worker : gone)
		{
			RemoveWorker(worker);
		}

		for (const auto& [worker, entry] : known)
		{
			if (m_workers.contains(worker))
			{
				continue;
			}

			LinkPair::Settings settings;
			settings.ownKind = LinkKind::Node;
			settings.ownNumber = m_number;
			settings.otherNumber = worker;
			settings.link = entry.link;
			settings.secret = entry.secret;
			const auto& pair = m_workers[worker] = std::make_unique<LinkPair>(m_now, settings, [this, worker = worker, link = entry.link](auth::IncomingPacket& content)
			{
				// Over a link that only waits for its last confirmations nobody gives orders any more.
				const auto it = m_workers.find(worker);
				const bool isUsed = it != m_workers.end() && it->second->GetSettings().link == link;
				return m_workerHandler && isUsed ? m_workerHandler(worker, content) : PacketParseResult::Pass;
			});

			// A worker without an address shares its port with the hub.
			const bool isAtHub = entry.address.empty();
			pair->Connect(m_io, isAtHub ? m_address : entry.address, isAtHub ? m_port : entry.port);
			workerLinked(worker);
		}
		return PacketParseResult::Pass;
	}

	void RealmLinks::RemoveWorker(const WorkerId worker)
	{
		// Not destroyed before the signal, which must not find it any more.
		const auto node = m_workers.extract(worker);
		if (!node.empty())
		{
			workerLost(worker, node.mapped()->GetSettings().link);
		}
	}
}
