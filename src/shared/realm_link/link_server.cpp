// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_server.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace mmo
{
	/// A connection of somebody who wants to log in, or has.
	class LinkServer::Client final : public auth::IConnectionListener, public std::enable_shared_from_this<Client>
	{
	public:
		explicit Client(LinkServer& server, std::shared_ptr<auth::Connection> connection)
			: connection(std::move(connection))
			, m_server(server)
			, m_connectedAt(server.m_now())
			, m_login(this->connection, server.m_settings.kind, server.m_lookup, [this](const LinkCredentials& provenCredentials, const BigNumber& key)
			{
				credentials = provenCredentials;
				sessionKey = key;
			})
		{
		}

		void connectionLost() override
		{
			const std::shared_ptr<Client> keepAlive = shared_from_this();
			m_server.OnConnectionLost(*this, LinkEnd::Closed);
		}

		void connectionMalformedPacket() override
		{
			WLOG(GetName() << " sent a malformed packet to the realm");
			connectionLost();
		}

		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			const std::shared_ptr<Client> keepAlive = shared_from_this();
			if (session)
			{
				const std::shared_ptr<LinkSession> keepSession = session;
				return keepSession->HandlePacket(packet);
			}
			if (!credentials)
			{
				return m_login.HandlePacket(packet);
			}
			if (packet.GetId() == auth::realm_link_packet::Resume)
			{
				return OnResume(packet);
			}

			WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " after the login of " << GetName());
			return PacketParseResult::Disconnect;
		}

	public:
		[[nodiscard]] const String& GetName() const { return m_login.GetName(); }

		/// Whether the login takes too long.
		[[nodiscard]] bool IsOverdue(const GameTime now) const { return !session && now >= m_connectedAt + LinkSession::SilenceLimit; }

		const std::shared_ptr<auth::Connection> connection;
		std::optional<LinkCredentials> credentials;
		BigNumber sessionKey;

		/// The member that uses this connection, 0 before it is linked.
		uint64 number = 0;
		std::shared_ptr<LinkSession> session;

	private:
		PacketParseResult OnResume(auth::IncomingPacket& packet)
		{
			Greeting greeting;
			if (!(packet
				>> io::read<uint64>(greeting.token)
				>> io::read<uint64>(greeting.hubToken)
				>> io::read<uint64>(greeting.number)
				>> io::read<uint64>(greeting.lastReceived)
				>> io::read_container<uint8>(greeting.publicAddress)
				>> io::read<uint16>(greeting.publicPort)
				>> io::read_container<uint8>(greeting.build)) || greeting.token == 0)
			{
				return PacketParseResult::Disconnect;
			}

			const uint64 given = m_server.Welcome(*this, greeting);
			connection->sendSinglePacket([this, given](auth::OutgoingPacket& answer)
			{
				answer.Start(auth::realm_link_packet::Resume);
				answer << io::write<uint64>(m_server.m_token) << io::write<uint64>(given) << io::write<uint64>(session ? session->GetLastReceived() : 0);
				answer.Finish();
			});
			if (given == 0 || !session)
			{
				return PacketParseResult::Disconnect;
			}

			// After the answer, because it repeats what the other side does not have. What it has from another hub does not count.
			if (!session->Attach(connection, greeting.hubToken == m_server.m_token ? greeting.lastReceived : 0))
			{
				ELOG(GetName() << " has packets this realm never sent");
				return PacketParseResult::Disconnect;
			}
			return PacketParseResult::Pass;
		}

	private:
		LinkServer& m_server;
		GameTime m_connectedAt;
		LinkLoginServer m_login;
	};

	String GetRemoteAddressText(const auth::Connection& connection)
	{
		try
		{
			return connection.getRemoteAddress().to_string();
		}
		catch (const asio::system_error& error)
		{
			WLOG("Somebody has gone during the login: " << error.what());
			return {};
		}
	}

	LinkServer::LinkServer(LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, const Settings& settings, Received received, const TokenGenerator& generate)
		: m_port(port)
		, m_lookup(std::move(lookup))
		, m_now(std::move(now))
		, m_settings(settings)
		, m_received(std::move(received))
		, m_nextNumber(settings.numbers.first)
	{
		if (!generate(m_token))
		{
			ELOG("There is no secure randomness, nobody can log in here");
			m_token = 0;
			return;
		}

		m_port.OnLogin(m_settings.kind, [this](const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)
		{
			const auto client = std::make_shared<Client>(*this, connection);
			m_clients.emplace(client.get(), client);
			connection->setListener(*client);
			return client->connectionPacketReceived(first);
		});
	}

	LinkServer::~LinkServer()
	{
		// Whoever ends for good has said so before. This may be a start that has failed.
		Stop(false);
	}

	LinkSession* LinkServer::Find(const uint64 number) const
	{
		const auto it = m_members.find(number);
		return it != m_members.end() ? it->second.session.get() : nullptr;
	}

	const LinkMember* LinkServer::FindMember(const uint64 number) const
	{
		const auto it = m_members.find(number);
		return it != m_members.end() ? &it->second.member : nullptr;
	}

	bool LinkServer::IsConnected(const uint64 number) const
	{
		const auto it = m_members.find(number);
		return it != m_members.end() && it->second.client;
	}

	void LinkServer::ForEach(const std::function<void(const LinkMember&, LinkSession&)>& callback) const
	{
		for (const auto& [number, entry] : m_members)
		{
			callback(entry.member, *entry.session);
		}
	}

	void LinkServer::Update()
	{
		std::vector<std::shared_ptr<Client>> dead;
		const GameTime now = m_now();
		for (const auto& [key, client] : m_clients)
		{
			if (client->IsOverdue(now) || (client->session && !client->session->Update()))
			{
				dead.push_back(client);
			}
		}
		for (const std::shared_ptr<Client>& client : dead)
		{
			WLOG("Closing the connection of " << client->GetName() << ": it is silent");
			Drop(*client, LinkEnd::Silent);
		}

		std::vector<std::pair<uint64, bool>> gone;
		for (const auto& [number, entry] : m_members)
		{
			if (entry.session->IsLost())
			{
				gone.emplace_back(number, entry.session->HasLeft());
			}
		}
		for (const auto& [number, hasLeft] : gone)
		{
			// The signal for one of them may have ended another one.
			if (m_members.contains(number))
			{
				GiveUp(number, hasLeft ? "it said goodbye" : "it was away for too long");
			}
		}
	}

	void LinkServer::Stop(const bool saysGoodbye)
	{
		m_port.OnLogin(m_settings.kind, nullptr);
		if (saysGoodbye)
		{
			for (const auto& [number, entry] : m_members)
			{
				entry.session->SayGoodbye();
			}
		}
		while (!m_clients.empty())
		{
			Drop(*m_clients.begin()->second, LinkEnd::Closed);
		}
		m_members.clear();
	}

	bool LinkServer::MayAdopt(const Client& client, const Greeting& greeting) const
	{
		return greeting.hubToken != 0 && greeting.hubToken != m_token && greeting.number != 0 && !m_members.contains(greeting.number) &&
			m_settings.numbers.isKnown && m_settings.numbers.isKnown(client.credentials->name, greeting.number);
	}

	uint64 LinkServer::Welcome(Client& client, const Greeting& greeting)
	{
		const auto known = std::ranges::find_if(m_members, [&client](const auto& entry) { return entry.second.member.credentials.id == client.credentials->id; });
		// If it names another hub, it was let in here, but has not heard of it yet.
		if (known != m_members.end() && known->second.token == greeting.token)
		{
			Entry& entry = known->second;
			if (entry.client)
			{
				Drop(*entry.client, LinkEnd::Closed);
			}
			ILOG(client.GetName() << " (" << known->first << ") is connected again");
			entry.client = &client;
			client.number = known->first;
			client.session = entry.session;
			return known->first;
		}

		const bool isAdopted = known == m_members.end() && MayAdopt(client, greeting);
		if (greeting.hubToken != 0 && !isAdopted)
		{
			// Was given up here, or logged in at another hub. What it had is gone, it has to start anew.
			WLOG(client.GetName() << " wants to continue a link this realm does not have");
			return 0;
		}

		if (known != m_members.end())
		{
			GiveUp(known->first, "a new process has its name");
		}

		const bool isOutOfNumbers = !isAdopted && m_nextNumber > m_settings.lastNumber;
		if (isOutOfNumbers || m_members.size() >= m_settings.maxMembers)
		{
			ELOG(client.GetName() << " is refused: " << (isOutOfNumbers ? "all numbers were used, the realm has to be restarted" : "there are too many already"));
			return 0;
		}

		const uint64 number = isAdopted ? greeting.number : m_nextNumber++;
		Entry& entry = m_members[number];
		entry.member.number = number;
		entry.member.credentials = *client.credentials;
		entry.member.sessionKey = client.sessionKey;
		entry.member.remoteAddress = GetRemoteAddressText(*client.connection);
		entry.member.publicAddress = greeting.publicAddress;
		entry.member.publicPort = greeting.publicPort;
		entry.member.build = greeting.build;
		entry.token = greeting.token;
		entry.session = std::make_shared<LinkSession>(m_now, m_settings.hold, [this, number](auth::IncomingPacket& packet) { return m_received(number, packet); });
		entry.client = &client;
		client.number = number;
		client.session = entry.session;
		ILOG(client.GetName() << (isAdopted ? " is taken over with number " : " has logged in with number ") << number);
		(isAdopted ? adopted : joined)(entry.member);
		return number;
	}

	void LinkServer::OnConnectionLost(Client& client, const LinkEnd end)
	{
		if (const auto it = m_members.find(client.number); it != m_members.end() && it->second.client == &client)
		{
			if (!it->second.session->HasLeft())
			{
				WLOG("The connection to " << client.GetName() << " (" << client.number << ") is interrupted");
			}
			it->second.client = nullptr;
			it->second.session->Detach(end);
		}
		m_clients.erase(&client);
	}

	void LinkServer::Drop(Client& client, const LinkEnd end)
	{
		const std::shared_ptr<auth::Connection> connection = client.connection;
		connection->resetListener();
		connection->close();
		OnConnectionLost(client, end);
	}

	void LinkServer::GiveUp(const uint64 number, const char* const reason)
	{
		const auto it = m_members.find(number);
		if (it == m_members.end())
		{
			return;
		}

		WLOG(it->second.member.credentials.name << " (" << number << ") is given up: " << reason);
		if (it->second.client)
		{
			Drop(*it->second.client, LinkEnd::Closed);
		}
		m_members.erase(it);
		lost(number);
	}
}
